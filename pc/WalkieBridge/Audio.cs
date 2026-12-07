using System.Buffers.Binary;
using System.Text;

namespace WalkieBridge;

public static class Audio
{
    public static async Task<byte[]> ReadLimited(Stream stream, int limit, CancellationToken ct)
    {
        using var buffer = new MemoryStream();
        byte[] chunk = new byte[8192];
        int n;
        while ((n = await stream.ReadAsync(chunk, ct)) > 0)
        {
            if (buffer.Length + n > limit) throw new AudioLimitException();
            buffer.Write(chunk, 0, n);
        }
        return buffer.ToArray();
    }

    public static bool Silent(byte[] pcm)
    {
        // Remove DC offset: a constant faulty microphone signal is not speech.
        double sum = 0, squares = 0;
        int count = pcm.Length / 2;
        for (int i = 0; i < pcm.Length; i += 2)
        {
            short sample = BinaryPrimitives.ReadInt16LittleEndian(pcm.AsSpan(i));
            sum += sample;
            squares += (double)sample * sample;
        }
        return count == 0 || Math.Sqrt(Math.Max(0, squares / count - Math.Pow(sum / count, 2))) < 60;
    }

    public static byte[] Wav(byte[] pcm, int rate)
    {
        byte[] wav = new byte[44 + pcm.Length];
        "RIFF"u8.CopyTo(wav);
        BinaryPrimitives.WriteInt32LittleEndian(wav.AsSpan(4), wav.Length - 8);
        "WAVEfmt "u8.CopyTo(wav.AsSpan(8));
        BinaryPrimitives.WriteInt32LittleEndian(wav.AsSpan(16), 16);
        BinaryPrimitives.WriteInt16LittleEndian(wav.AsSpan(20), 1);
        BinaryPrimitives.WriteInt16LittleEndian(wav.AsSpan(22), 1);
        BinaryPrimitives.WriteInt32LittleEndian(wav.AsSpan(24), rate);
        BinaryPrimitives.WriteInt32LittleEndian(wav.AsSpan(28), rate * 2);
        BinaryPrimitives.WriteInt16LittleEndian(wav.AsSpan(32), 2);
        BinaryPrimitives.WriteInt16LittleEndian(wav.AsSpan(34), 16);
        "data"u8.CopyTo(wav.AsSpan(36));
        BinaryPrimitives.WriteInt32LittleEndian(wav.AsSpan(40), pcm.Length);
        pcm.CopyTo(wav, 44);
        return wav;
    }

    public static byte[] FromWav(byte[] wav)
    {
        if (wav.Length < 44 || !wav.AsSpan(0, 4).SequenceEqual("RIFF"u8) || !wav.AsSpan(8, 4).SequenceEqual("WAVE"u8))
            throw new ProviderException("The speech synthesis did not produce a WAV file.");
        bool formatOk = false;
        byte[]? pcm = null;
        for (int pos = 12; pos <= wav.Length - 8;)
        {
            uint size = BinaryPrimitives.ReadUInt32LittleEndian(wav.AsSpan(pos + 4));
            if (size > wav.Length - pos - 8) throw new ProviderException("Truncated WAV file.");
            var data = wav.AsSpan(pos + 8, (int)size);
            if (wav.AsSpan(pos, 4).SequenceEqual("fmt "u8))
            {
                formatOk = size >= 16 && BinaryPrimitives.ReadInt16LittleEndian(data) == 1 &&
                    BinaryPrimitives.ReadInt16LittleEndian(data[2..]) == 1 &&
                    BinaryPrimitives.ReadInt32LittleEndian(data[4..]) == Settings.OutputRate &&
                    BinaryPrimitives.ReadInt16LittleEndian(data[14..]) == 16;
            }
            if (wav.AsSpan(pos, 4).SequenceEqual("data"u8)) pcm = data.ToArray();
            pos += 8 + (int)size + ((int)size & 1);
        }
        if (!formatOk || pcm is null || pcm.Length == 0 || pcm.Length % 2 != 0 || pcm.Length > Settings.MaxOutput)
            throw new ProviderException("The speech must be 24 kHz / 16-bit mono PCM, up to 45 seconds.");
        return pcm;
    }

    public static string Clip(string text, int length) => string.Concat(text.EnumerateRunes().Take(length).Select(r => r.ToString()));

    public static byte[] Tone()
    {
        var pcm = new byte[Settings.OutputRate * 2];
        for (int i = 0; i < pcm.Length / 2; i++)
        {
            double t = (double)i / Settings.OutputRate;
            double fade = Math.Min(1, Math.Min(t * 40, (1 - t) * 40));
            short value = (short)(2500 * fade * Math.Sin(2 * Math.PI * (t < .5 ? 523 : 659) * t));
            BinaryPrimitives.WriteInt16LittleEndian(pcm.AsSpan(2 * i), value);
        }
        return pcm;
    }
}

public sealed class AudioLimitException : Exception;
public sealed class NoSpeechException : Exception;
public sealed class ProviderException(string message) : Exception(message);
