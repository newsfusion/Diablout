/**
 * @file minitext.cpp
 *
 * Implementation of scrolling dialog text.
 */
#include "minitext.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "DiabloUI/ui_flags.hpp"
#include "control/control.hpp"
#include "engine/clx_sprite.hpp"
#include "engine/dx.h"
#include "engine/load_cel.hpp"
#include "engine/render/clx_render.hpp"
#include "engine/render/primitive_render.hpp"
#include "engine/render/text_render.hpp"
#include "fallout_dialog.hpp"
#include "fallout_mod.hpp"
#include "panels/quest_log.hpp"
#include "tables/playerdat.hpp"
#include "tables/textdat.h"
#include "utils/language.h"
#include "utils/timer.hpp"

namespace devilution {

bool qtextflag;
Point FalloutSpeechAnchor;

void DrawFalloutSpeech(const Surface &out, std::span<const std::string> lines)
{
	const FalloutDialogText dialog;
	constexpr int Spacing = 14;
	const int width = std::min(FalloutSpeechWidth + 4, out.w());
	const int x = std::clamp(FalloutSpeechAnchor.x - width / 2, 0, out.w() - width);
	int y = std::max(3, FalloutSpeechAnchor.y - static_cast<int>(lines.size()) * Spacing);
	for (const auto &line : lines) {
		DrawString(out, line, { { x, y }, { width, Spacing } },
		    { .flags = UiFlags::AlignCenter | UiFlags::ColorYellow | UiFlags::Outlined, .lineHeight = Spacing });
		y += Spacing;
	}
	// Keep simultaneous messages clear of the speaker's words.
	FalloutSpeechAnchor.y -= static_cast<int>(lines.size()) * Spacing + 5;
}

namespace {

/** Vertical speed of the scrolling text in ms/px */
int qtextSpd;
/** Start time of scrolling */
uint32_t ScrollStart;
uint32_t SpeechDuration;
constexpr size_t LinesPerPage = 3;
/** Graphics for the window border */
OptionalOwnedClxSpriteList pTextBoxCels;

/** Pixels for a line of text and the empty space under it (Diablo's; the Fallout mod's font is smaller). */
const int DiabloLineHeight = 38;

int LineHeight()
{
	return FalloutQuestTextLineHeight(DiabloLineHeight);
}

std::vector<std::string> TextLines;

void LoadText(std::string_view text)
{
	TextLines.clear();

	const FalloutDialogText falloutDialog;
	const bool speech = IsFalloutModActive();
	const std::string paragraphs = WordWrapString(text, speech ? FalloutSpeechWidth : 543, speech ? GameFont12 : GameFont30);

	size_t previous = 0;
	while (true) {
		const size_t next = paragraphs.find('\n', previous);
		const auto line = std::string_view(paragraphs).substr(previous, next - previous);
		if (!speech || line.find_first_not_of(" \r\t") != std::string_view::npos)
			TextLines.emplace_back(line);
		if (next == std::string::npos)
			break;
		previous = next + 1;
	}
}

/**
 * @brief Calculate the speed the current text should scroll to match the given audio
 * @param nSFX The index of the sound in the sgSFX table
 * @return ms/px
 */
uint32_t CalculateTextSpeed(SfxID nSFX)
{
	const auto numLines = static_cast<uint32_t>(TextLines.size());

#ifndef NOSOUND
	uint32_t sfxFrames = GetSFXLength(nSFX);
	if (sfxFrames == 0)
		sfxFrames = numLines * 3000;
#else
	// Sound is disabled -- estimate length from the number of lines.
	uint32_t sfxFrames = numLines * 3000;
#endif
	if (IsFalloutModActive()) {
		// Keep the last page up through the recording, even for short clips.
		SpeechDuration = std::max(sfxFrames, numLines * 950U + 900U);
		return 1;
	}
	assert(sfxFrames != 0);

	uint32_t textHeight = LineHeight() * numLines;
	textHeight += LineHeight() * 5; // adjust so when speaker is done two line are left
	assert(textHeight != 0);

	return sfxFrames / textHeight;
}

int CalculateTextPosition()
{
	const uint32_t currTime = GetMillisecondsSinceStartup();

	const int y = ((currTime - ScrollStart) / qtextSpd) - 260;

	const auto textHeight = static_cast<int>(LineHeight() * TextLines.size());
	if (y >= textHeight)
		qtextflag = false;

	return y;
}

/**
 * @brief Draw the current text in the quest dialog window
 */
void DrawQTextContent(const Surface &out)
{
	const int y = CalculateTextPosition();

	const int sx = GetUIRectangle().position.x + 48;
	const int lineHeight = LineHeight();
	const int sy = 0 - (y % lineHeight);

	const unsigned int skipLines = y / lineHeight;

	const FalloutDialogText falloutDialog;
	const int visibleLines = 260 / lineHeight + 2; // The text window is 260 px high (DrawQText).
	for (int i = 0; i < visibleLines; i++) {
		const unsigned int lineNumber = skipLines + i;
		if (lineNumber >= TextLines.size()) {
			continue;
		}

		const std::string &line = TextLines[lineNumber];
		if (line.empty()) {
			continue;
		}

		DrawString(out, line, { { sx, sy + (i * lineHeight) }, { 543, DiabloLineHeight } },
		    { .flags = UiFlags::FontSize30 | UiFlags::ColorGold });
	}
}

} // namespace

void FreeQuestText()
{
	pTextBoxCels = std::nullopt;
}

void InitQuestText()
{
	pTextBoxCels = LoadCel("data\\textbox", 591);
}

void InitQTextMsg(_speech_id m)
{
	SfxID sfxnr = Speeches[m].sfxnr;
	switch (sfxnr) {
	case SfxID::Warrior1:
		sfxnr = GetHeroSound(MyPlayer->_pClass, HeroSpeech::ChamberOfBoneLore);
		break;
	case SfxID::Warrior10:
		sfxnr = GetHeroSound(MyPlayer->_pClass, HeroSpeech::ValorLore);
		break;
	case SfxID::Warrior11:
		sfxnr = GetHeroSound(MyPlayer->_pClass, HeroSpeech::HallsOfTheBlindLore);
		break;
	case SfxID::Warrior12:
		sfxnr = GetHeroSound(MyPlayer->_pClass, HeroSpeech::WarlordOfBloodLore);
		break;
	case SfxID::Warrior54:
		sfxnr = GetHeroSound(MyPlayer->_pClass, HeroSpeech::InSpirituSanctum);
		break;
	case SfxID::Warrior55:
		sfxnr = GetHeroSound(MyPlayer->_pClass, HeroSpeech::PraedictumOtium);
		break;
	case SfxID::Warrior56:
		sfxnr = GetHeroSound(MyPlayer->_pClass, HeroSpeech::EfficioObitusUtInimicus);
		break;
	default:
		break;
	}
	if (Speeches[m].scrlltxt) {
		QuestLogIsOpen = false;
		LoadText(_(Speeches[m].txtstr));
		qtextflag = true;
		qtextSpd = CalculateTextSpeed(sfxnr);
		ScrollStart = GetMillisecondsSinceStartup();
	} else {
		FalloutBossLine(sfxnr);
	}
	PlaySFX(sfxnr);
}

void DrawQTextBack(const Surface &out)
{
	const Point uiPosition = GetUIRectangle().position;
	ClxDraw(out, uiPosition + Displacement { 24, 327 }, (*pTextBoxCels)[0]);
	const FalloutDialogText falloutDialog;
	if (!FalloutDialogBack(out, uiPosition.x + 27, uiPosition.y + 28, 585, 297))
		DrawHalfTransparentRectTo(out, uiPosition.x + 27, uiPosition.y + 28, 585, 297);
}

void DrawQText(const Surface &out)
{
	if (IsFalloutModActive()) {
		const uint32_t elapsed = GetMillisecondsSinceStartup() - ScrollStart;
		if (elapsed >= SpeechDuration || TextLines.empty()) {
			qtextflag = false;
			return;
		}
		const size_t pages = (TextLines.size() + LinesPerPage - 1) / LinesPerPage;
		const size_t first = (static_cast<uint64_t>(elapsed) * pages / SpeechDuration) * LinesPerPage;
		DrawFalloutSpeech(out, std::span<const std::string>(TextLines).subspan(first, std::min(LinesPerPage, TextLines.size() - first)));
		return;
	}
	DrawQTextBack(out);
	DrawQTextContent(out.subregionY(GetUIRectangle().position.y + 49, 260));
}

} // namespace devilution
