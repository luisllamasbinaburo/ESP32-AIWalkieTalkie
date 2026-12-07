// The screen of the walkie-talkie, drawn into an off-screen canvas.
// It only draws what it is told: no WiFi, audio or buttons here, so the PC simulator builds it as is.
#pragma once

#include <M5Unified.h>
#include <string>
#include <vector>

enum class Phase : uint8_t
{
	Connecting, // waiting for WiFi
	Ready,      // nothing said yet: hold A to talk
	Recording,  // A held: the microphone streams to the PC
	Thinking,   // the PC transcribes and asks the AI
	Answer,     // the reply is on the screen
	Speaking,   // the reply is being spoken on the device
	Error,      // something failed: a notice with what to do
};

enum class Provider : uint8_t { Unknown, OpenAI, Codex, ClaudeCode, Demo };

// Everything that changes from one frame to the next
struct WalkieStatus
{
	Phase phase = Phase::Connecting;
	bool wifi = false;
	bool bridge = false;        // the PC bridge answered its last health check
	int battery = -1;           // percent, -1 when unknown
	Provider provider = Provider::Unknown;
	bool voiceOnDevice = false; // the answer is spoken by the device, not by the PC
	uint32_t now = 0;           // ms, drives the animations
	uint32_t elapsed = 0;       // ms in the current phase
	uint32_t maxRecord = 20000; // ms
	float holdProgress = 0;     // 0..1 while B is held for a new conversation
};

class WalkieView
{
public:
	// touchButtons: the Core2 has three touch buttons under the screen, the footer labels each one
	void begin(int32_t width, int32_t height, bool touchButtons);

	void setConversation(const char* youUtf8, const char* replyUtf8);
	void clearConversation();
	bool hasConversation() const { return !_reply.empty(); }
	void setNotice(const char* titleUtf8, const char* bodyUtf8);

	void nextPage();
	size_t page() const { return _page; }
	size_t pageCount() const;

	void clearLevels() { _levels.clear(); }
	void pushLevel(uint8_t level); // 0..100, one per audio block

	void draw(M5Canvas& c, const WalkieStatus& s) const;

private:
	struct Labels { const char* a; const char* b; };

	void drawHeader(M5Canvas& c, const WalkieStatus& s) const;
	void drawFooter(M5Canvas& c, const WalkieStatus& s, Labels labels) const;
	void drawConnecting(M5Canvas& c, const WalkieStatus& s) const;
	void drawReady(M5Canvas& c, const WalkieStatus& s) const;
	void drawRecording(M5Canvas& c, const WalkieStatus& s) const;
	void drawThinking(M5Canvas& c, const WalkieStatus& s) const;
	void drawAnswer(M5Canvas& c) const;
	void drawError(M5Canvas& c) const;

	int32_t _w = 240, _h = 135;
	int _k = 1;           // text scale of the body: 1 on the StickC Plus, 2 on the Core2
	bool _touch = false;
	int32_t _pad = 7, _headerH = 16, _footerH = 14, _lineH = 11;
	size_t _cols = 37, _rows = 7;

	std::string _you;
	std::vector<std::string> _reply;
	std::string _noticeTitle;
	std::vector<std::string> _notice;
	size_t _page = 0;
	std::vector<uint8_t> _levels;
};
