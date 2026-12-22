// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "textfield.h"

#include "clipboard.h"
#include "frame_mgr.h"
#include "inline_color.h"
#include "text_component.h"
#include "utf8_utils.h"
#include "hyperlink.h"

#include "log/default_log_levels.h"

#include <algorithm>
#include <cstdlib>
#include <limits>


namespace mmo
{
	namespace
	{
		constexpr Key VK_CONTROL = 0x11;
		constexpr Key VK_C = 0x43;
		constexpr Key VK_V = 0x56;
		constexpr Key VK_X = 0x58;
	}

	TextField::TextField(const std::string& type, const std::string& name)
		: Frame(type, name)
		, m_masked(false)
		, m_maskCodePoint('*')
		, m_maskTextDirty(true)
		, m_cursor(0)
		, m_horzAlign(HorizontalAlignment::Left)
		, m_vertAlign(VerticalAlignment::Center)
		, m_enabledColor(1.0f, 1.0f, 1.0f)
		, m_disabledColor(0.5f, 0.5f, 0.5f)
		, m_textAreaOffset(Point(10.0f, 10.0f), Size())
		, m_acceptsTab(false)
		, m_scrollOffset(0.0f)
		, m_parsedTextDirty(true)
	{
		// Add the masked property
		m_propConnections += AddProperty("Masked", "false").Changed.connect(this, &TextField::OnMaskedPropChanged);
		m_propConnections += AddProperty("AcceptsTab", "false").Changed.connect(this, &TextField::OnAcceptTabChanged);
		m_propConnections += AddProperty("MultiLine", "false").Changed.connect(this, &TextField::OnMultiLinePropChanged);
		m_propConnections += AddProperty("MaxLength", "0").Changed.connect(this, &TextField::OnMaxLengthPropChanged);
		m_propConnections += AddProperty("AllowedCharacters", "").Changed.connect(this, &TextField::OnAllowedCharactersPropChanged);
		m_propConnections += AddProperty("EnabledTextColor", "FFFFFFFF").Changed.connect(this, &TextField::OnEnabledTextColorChanged);
		m_propConnections += AddProperty("DisabledTextColor", "FF808080").Changed.connect(this, &TextField::OnDisabledTextColorChanged);

		// Text fields are focusable by default
		m_focusable = true;
	}

	void TextField::Copy(Frame & other)
	{
		Frame::Copy(other);

		const auto otherTextField = dynamic_cast<TextField*>(&other);
		if (!otherTextField)
		{
			return;
		}

		otherTextField->m_textAreaOffset = m_textAreaOffset;
		otherTextField->m_cursor = m_cursor;
		otherTextField->m_masked = m_masked;
		otherTextField->m_vertAlign = m_vertAlign;
		otherTextField->m_horzAlign = m_horzAlign;
		otherTextField->m_acceptsTab = m_acceptsTab;
		otherTextField->m_enabledColor = m_enabledColor;
		otherTextField->m_disabledColor = m_disabledColor;
		otherTextField->m_scrollOffset = m_scrollOffset;
		otherTextField->m_parsedTextDirty = true;
		otherTextField->m_multiLine = m_multiLine;
		otherTextField->m_maxLength = m_maxLength;
		otherTextField->m_allowedCharacters = m_allowedCharacters;
		otherTextField->m_lineCacheDirty = true;
	}

	void TextField::SetMultiLine(const bool value)
	{
		if (m_multiLine != value)
		{
			m_multiLine = value;
			m_scrollOffset = 0.0f;
			m_vertScrollOffset = 0.0f;
			m_lineCacheDirty = true;
			Invalidate();
		}
	}

	void TextField::SetTextMasked(bool value)
	{
		if (m_masked != value)
		{
			m_masked = value;
			m_needsRedraw = true;
		}
	}

	void TextField::SetText(std::string text)
	{
		// Call base implementation first
		Frame::SetText(std::move(text));
		
		// Reset scroll offsets when text is set
		m_scrollOffset = 0.0f;
		m_vertScrollOffset = 0.0f;
		
		// Mark for reparsing first
		m_parsedTextDirty = true;
		
		// Set cursor to the end of the new text
		UpdateParsedText();
		const std::size_t textLength = m_masked ? utf8::length(GetVisualText()) : utf8::length(m_parsedText.plainText);
		m_cursor = static_cast<int32>(textLength);
		
		// Ensure cursor is visible
		EnsureCursorVisible();
	}

	void TextField::SetMaskCodePoint(std::string::value_type value)
	{
		if (m_maskCodePoint != value)
		{
			m_maskCodePoint = value;
			m_maskTextDirty = true;

			if (m_masked)
			{
				m_needsRedraw = true;
			}
		}
	}

	float TextField::GetCaretPixelOffset(float uiScale) const
	{
		const FontPtr font = GetFont();
		if (!font) return 0.0f;

		// Make sure we have up-to-date parsed text
		const_cast<TextField*>(this)->UpdateParsedText();

		float offset = 0.0f;
		
		// Use the plain text for cursor calculations when not masked
		const std::string& textForCalculation = m_masked ? GetVisualText() : m_parsedText.plainText;
		
		// Process each character up to the caret position
		std::size_t charIndex = 0;
		
		for (std::size_t byteIndex = 0; byteIndex < textForCalculation.length() && charIndex < static_cast<std::size_t>(m_cursor);)
		{
			std::size_t iterations = 1;
			uint32_t codepoint;
			
			// Handle special ASCII control characters
			if (byteIndex < textForCalculation.length() && textForCalculation[byteIndex] == '\t')
			{
				codepoint = ' ';
				iterations = 4;
				byteIndex++;
			}
			else
			{
				// Process UTF-8 character
				size_t startPos = byteIndex;
				codepoint = utf8::next_codepoint(textForCalculation, byteIndex);
				
				// If we couldn't decode a valid codepoint, skip this byte
				if (codepoint == 0 && startPos < byteIndex)
				{
					continue;
				}
			}

			if (const FontGlyph* glyph = font->GetGlyphData(m_masked ? m_maskCodePoint : codepoint))
			{
				offset += glyph->GetAdvance(uiScale) * iterations;
			}
			
			// Increment character index (one Unicode codepoint = one character)
			charIndex++;
		}

		return offset;
	}

	const std::string & TextField::GetVisualText() const
	{
		if (m_masked)
		{
			if (m_maskTextDirty)
			{
				m_maskText.clear();

				// Count the number of Unicode characters in the text
				size_t charCount = utf8::length(m_text);
				
				// Create a string with the mask character repeated for each Unicode character
				for (size_t i = 0; i < charCount; ++i)
				{
					utf8::append_codepoint(m_maskText, static_cast<uint32_t>(m_maskCodePoint));
				}

				m_maskTextDirty = false;
			}

			return m_maskText;
		}

		return Frame::GetVisualText();
	}

	int32 TextField::GetCursorAt(const Point & position)
	{
		// Get the font to use
		FontPtr font = GetFont();
		if (!font)
		{
			return -1;
		}

		const float textScale = FrameManager::Get().GetTextScale();

		// Update parsed text
		UpdateParsedText();

		// Use the plain text for cursor calculations when not masked
		const std::string& textForCalculation = m_masked ? GetVisualText() : m_parsedText.plainText;

		if (IsMultiLine())
		{
			const auto& lines = GetLineLayout();
			const float lineHeight = font->GetHeight(textScale);
			if (lines.empty() || lineHeight <= 0.0f)
			{
				return 0;
			}

			const float uiScale = FrameManager::Get().GetUIScaleSize().height;

			// Pick the visual line from the y coordinate (position.y already
			// contains the vertical scroll offset, applied by OnMouseDown)
			const float localY = position.y - m_textAreaOffset.top * uiScale;
			std::size_t lineIndex = 0;
			if (localY > 0.0f)
			{
				lineIndex = std::min(static_cast<std::size_t>(localY / lineHeight), lines.size() - 1);
			}

			// Walk the line's glyphs to find the column at the x coordinate
			const TextWrapLine& line = lines[lineIndex];
			const float localX = position.x - m_textAreaOffset.left * uiScale;

			float x = 0.0f;
			std::size_t column = 0;

			for (std::size_t byteIndex = line.startByte; byteIndex < line.endByte && byteIndex < textForCalculation.length();)
			{
				std::size_t iterations = 1;
				uint32_t codepoint;

				if (textForCalculation[byteIndex] == '\t')
				{
					codepoint = ' ';
					iterations = 4;
					byteIndex++;
				}
				else
				{
					const std::size_t startPos = byteIndex;
					codepoint = utf8::next_codepoint(textForCalculation, byteIndex);
					if (codepoint == 0 && startPos < byteIndex)
					{
						continue;
					}
				}

				if (const FontGlyph* glyph = font->GetGlyphData(codepoint))
				{
					const float advance = glyph->GetAdvance(textScale) * static_cast<float>(iterations);
					if (x + advance > localX)
					{
						break;
					}
					x += advance;
				}

				column++;
			}

			return static_cast<int32>(GetCaretIndexAt(lines, lineIndex, column));
		}

		// The position is in pixels relative to the frame with the scroll offset already added, so
		// the text starts at the scaled left offset. The offset is authored in UI units and must be
		// scaled before it can be compared with pixels; a click past the end of the text falls out
		// of the loop below with the full length.
		const float adjustedX = position.x;
		const float textLeft = GetScaledTextAreaOffset().left;
		if (adjustedX <= textLeft)
		{
			return 0;
		}

		// Now iterate the string value
		float x = textLeft;
		
		// Character index (not byte index)
		int32 charIndex = 0;
		
		// Iterate through UTF-8 string
		for (std::size_t byteIndex = 0; byteIndex < textForCalculation.length();)
		{
			uint32_t codepoint;
			
			// Handle tab character separately
			if (textForCalculation[byteIndex] == '\t')
			{
				codepoint = ' '; // Use space as substitute for width calculation
				byteIndex++;
				
				// Get glyph information
				const FontGlyph* glyph = font->GetGlyphData(m_masked ? m_maskCodePoint : codepoint);
				if (glyph != nullptr)
				{                
					// Calculate width with tab's 4x space
					const float advance = glyph->GetAdvance(textScale) * 4;
					if (x + advance > adjustedX)
					{
						return charIndex;
					}
					// Advance position
					x += advance;
				}
			}
			else
			{
				// Process UTF-8 character
				size_t startPos = byteIndex;
				codepoint = utf8::next_codepoint(textForCalculation, byteIndex);
				
				// Skip if invalid codepoint
				if (codepoint == 0 && startPos < byteIndex)
				{
					continue;
				}
				
				// Get glyph information
				const FontGlyph* glyph = font->GetGlyphData(m_masked ? m_maskCodePoint : codepoint);
				if (glyph != nullptr)
				{                
					// Advance offset
					const float advance = glyph->GetAdvance(textScale);
					if (x + advance > adjustedX)
					{
						return charIndex;
					}
					// Advance position
					x += advance;
				}
			}

			// Increase character index
			charIndex++;
		}

		return charIndex;
	}

	void TextField::SetHorzAlignment(HorizontalAlignment value)
	{
		m_horzAlign = value;
		Invalidate();
	}

	void TextField::SetVertAlignment(VerticalAlignment value)
	{
		m_vertAlign = value;
		Invalidate();
	}

	void TextField::SetEnabledTextColor(const Color & value)
	{
		m_enabledColor = value;
		Invalidate();
	}

	void TextField::SetDisabledTextColor(const Color & value)
	{
		m_disabledColor = value;
		Invalidate();
	}

	void TextField::SetTextAreaOffset(const Rect& offset)
	{
		m_textAreaOffset = offset;
		Invalidate();
	}

	Rect TextField::GetScaledTextAreaOffset() const
	{
		// The renderer has always scaled the offsets with the UI scale height; keep that so text,
		// caret and clicks agree on one value.
		const float scale = FrameManager::Get().GetUIScaleSize().height;
		return Rect(
			m_textAreaOffset.left * scale,
			m_textAreaOffset.top * scale,
			m_textAreaOffset.right * scale,
			m_textAreaOffset.bottom * scale);
	}

	Rect TextField::GetTextAreaRect() const
	{
		Rect area = const_cast<TextField*>(this)->GetAbsoluteFrameRect();
		const Rect offset = GetScaledTextAreaOffset();
		area.left += offset.left;
		area.top += offset.top;
		area.right -= offset.right;
		area.bottom -= offset.bottom;
		return area;
	}

	float TextField::GetCursorOffset() const
	{
		// Relative to the text area: the renderer adds the text area's left edge itself. This used to
		// add the left offset here as well, so the caret sat one (scaled) offset right of the text.
		if (m_cursor <= 0)
		{
			return 0.0f;
		}

		return GetCaretPixelOffset(FrameManager::Get().GetTextScale());
	}

	bool TextField::OnMouseDown(MouseButton button, int32 buttons, const Point & position)
	{
		// If the left mouse button is pressed...
		if (button == MouseButton::Left)
		{
			// Convert position to local position
			Point localPosition = position - GetAbsoluteFrameRect().GetPosition();

			// Adjust for scroll offset
			localPosition.x += m_scrollOffset;
			localPosition.y += m_vertScrollOffset;
			
			// Try to find cursor position
			m_cursor = GetCursorAt(localPosition);
			
			// Check if we clicked on a hyperlink
			int hyperlinkIndex = FindHyperlinkAtPosition(m_cursor);
			if (hyperlinkIndex >= 0)
			{
				// Don't place cursor inside hyperlink, trigger hyperlink event instead
				UpdateParsedText();
				const auto& hyperlink = m_parsedText.hyperlinks[hyperlinkIndex];
				TriggerEvent("HYPERLINK_CLICKED", this, hyperlink.type, hyperlink.payload);
				
				// Move cursor to after the hyperlink (plainTextEnd is already the position after)
				m_cursor = static_cast<int32>(hyperlink.plainTextEnd);
			}

			// Ensure cursor is visible
			EnsureCursorVisible();

			// Redraw to display the cursor
			m_needsRedraw = true;
		}

		// Raise the signal from the super class
		bool consumed = Frame::OnMouseDown(button, buttons, position);
		abort_emission();
		return true;
	}

	bool TextField::OnMouseUp(MouseButton button, int32 buttons, const Point& position)
	{
		bool consumed = Frame::OnMouseUp(button, buttons, position);
		abort_emission();
		return true;
	}

	void TextField::OnKeyDown(Key key)
	{
		abort_emission();

		const bool controlDown = FrameManager::Get().IsKeyDown(VK_CONTROL);
		if (controlDown)
		{
			if (key == VK_C)
			{
				CopyToClipboard();
				return;
			}

			if (key == VK_X)
			{
				CutToClipboard();
				return;
			}

			if (key == VK_V)
			{
				PasteFromClipboard();
				return;
			}
		}

		if (!AcceptsTab() && key == 0x09)        // VK_TAB
		{
			return;
		}

		if (key == 0x0D)    // VK_RETURN
		{
			return;
		}
		
		if (key == 0x08)        // VK_BACKSPACE
		{
			if (m_text.empty() || m_cursor <= 0)
				return;

			// Update parsed text first to ensure consistency
			UpdateParsedText();

			// Check if we're deleting a hyperlink (cursor - 1 is inside a hyperlink)
			int hyperlinkIndex = FindHyperlinkAtPosition(m_cursor - 1);
			if (hyperlinkIndex >= 0)
			{
				DeleteHyperlink(hyperlinkIndex);
				EnsureCursorVisible();
				return;
			}

			// Handle deletion when hyperlinks are present
			if (!m_parsedText.hyperlinks.empty())
			{
				// Validate cursor position first
				const std::size_t plainTextLength = utf8::length(m_parsedText.plainText);
				if (m_cursor > static_cast<int32>(plainTextLength))
				{
					// Cursor is beyond text, move to end
					m_cursor = static_cast<int32>(plainTextLength);
				}
				
				if (m_cursor > 0)
				{
					// Use rebuild approach for complex hyperlink cases
					std::size_t targetPlainLength = m_cursor - 1;
					std::string newText = RebuildTextForPlainLength(targetPlainLength);
					m_text = newText;
					
					// Update cursor
					m_cursor--;
					
					// Ensure cursor is within bounds after rebuild
					m_parsedTextDirty = true;
					UpdateParsedText();
					const std::size_t newPlainTextLength = utf8::length(m_parsedText.plainText);
					if (m_cursor > static_cast<int32>(newPlainTextLength))
					{
						m_cursor = static_cast<int32>(newPlainTextLength);
					}
				}
			}
			else
			{
				// No hyperlinks - simple case, work directly with raw text
				if (m_cursor > 0)
				{
					std::size_t bytePos = utf8::byte_index(m_text, m_cursor);
					std::size_t prevCharBytePos = bytePos;
					
					// Find the start byte of the previous character
					do {
						prevCharBytePos--;
					} while (prevCharBytePos > 0 && (m_text[prevCharBytePos] & 0xC0) == 0x80);
					
					// Delete the character from the raw text
					m_text.erase(prevCharBytePos, bytePos - prevCharBytePos);
					
					// Update cursor
					m_cursor--;
				}
			}

			OnTextChanged();
			EnsureCursorVisible();

			m_needsLayout = true;
			m_needsRedraw = true;
		}
		else if (key == 0x25)   // VK_LEFT
		{
			if (m_cursor > 0)
			{
				// Check if we're moving into a hyperlink
				int hyperlinkIndex = FindHyperlinkAtPosition(m_cursor - 1);
				if (hyperlinkIndex >= 0)
				{
					// Jump to the start of the hyperlink
					UpdateParsedText();
					m_cursor = static_cast<int32>(m_parsedText.hyperlinks[hyperlinkIndex].plainTextStart);
				}
				else
				{
					m_cursor--;
				}
				EnsureCursorVisible();
				m_needsRedraw = true;
			}
		}
		else if (key == 0x27)   // VK_RIGHT
		{
			UpdateParsedText();
			const std::size_t textLength = m_masked ? utf8::length(GetVisualText()) : utf8::length(m_parsedText.plainText);
			
			if (m_cursor < static_cast<int32>(textLength))
			{
				// Check if we're moving into a hyperlink
				int hyperlinkIndex = FindHyperlinkAtPosition(m_cursor);
				if (hyperlinkIndex >= 0)
				{
					// Jump to the end of the hyperlink
					UpdateParsedText();
					m_cursor = static_cast<int32>(m_parsedText.hyperlinks[hyperlinkIndex].plainTextEnd);
				}
				else
				{
					m_cursor++;
				}
				EnsureCursorVisible();
				m_needsRedraw = true;
			}
		}
		else if (key == 0x26)   // VK_UP
		{
			if (IsMultiLine())
			{
				MoveCaretLine(-1);
			}
		}
		else if (key == 0x28)   // VK_DOWN
		{
			if (IsMultiLine())
			{
				MoveCaretLine(1);
			}
		}
		else if (key == 0x24)   // VK_HOME
		{
			if (IsMultiLine())
			{
				// Move to the start of the current visual line
				const auto& lines = GetLineLayout();
				const TextCaretLocation location = GetCaretLineColumn();
				m_cursor = static_cast<int32>(GetCaretIndexAt(lines, location.line, 0));
			}
			else
			{
				m_cursor = 0;
			}
			EnsureCursorVisible();
			m_needsRedraw = true;
		}
		else if (key == 0x23)   // VK_END
		{
			if (IsMultiLine())
			{
				// Move to the end of the current visual line
				const auto& lines = GetLineLayout();
				const TextCaretLocation location = GetCaretLineColumn();
				m_cursor = static_cast<int32>(GetCaretIndexAt(lines, location.line, std::numeric_limits<std::size_t>::max()));
			}
			else
			{
				UpdateParsedText();
				const std::size_t textLength = m_masked ? utf8::length(GetVisualText()) : utf8::length(m_parsedText.plainText);
				m_cursor = static_cast<int32>(textLength);
			}
			EnsureCursorVisible();
			m_needsRedraw = true;
		}
	}

	void TextField::MoveCaretLine(const int delta)
	{
		const auto& lines = GetLineLayout();
		const TextCaretLocation location = GetCaretLineColumn();

		if (delta < 0 && location.line == 0)
		{
			return;
		}

		const std::size_t targetLine = delta < 0 ? location.line - 1 : location.line + 1;
		if (targetLine >= lines.size())
		{
			return;
		}

		m_cursor = static_cast<int32>(GetCaretIndexAt(lines, targetLine, location.column));

		// Don't place the caret inside a hyperlink token
		const int hyperlinkIndex = FindHyperlinkAtPosition(m_cursor);
		if (hyperlinkIndex >= 0)
		{
			m_cursor = static_cast<int32>(m_parsedText.hyperlinks[hyperlinkIndex].plainTextEnd);
		}

		EnsureCursorVisible();
		m_needsRedraw = true;
	}

	void TextField::OnKeyChar(uint16 codepoint)
	{
		abort_emission();

		// WM_CHAR delivers UTF-16 code units: a character beyond U+FFFF (most emoji) arrives as a
		// high surrogate followed by a low one. Keep the first half until the second arrives, as
		// encoding either half on its own produces invalid UTF-8.
		uint32 character = codepoint;
		if (codepoint >= 0xD800 && codepoint <= 0xDBFF)
		{
			m_pendingHighSurrogate = codepoint;
			return;
		}

		if (codepoint >= 0xDC00 && codepoint <= 0xDFFF)
		{
			const uint16 highSurrogate = m_pendingHighSurrogate;
			m_pendingHighSurrogate = 0;
			if (highSurrogate == 0)
			{
				return;
			}

			character = 0x10000 + ((static_cast<uint32>(highSurrogate) - 0xD800) << 10) + (codepoint - 0xDC00);
		}
		else
		{
			m_pendingHighSurrogate = 0;
		}

		if (!AcceptsTab() && character == 0x09)     // VK_TAB
		{
			return;
		}

		if (character == 0x0D || character == 0x0A)  // VK_RETURN / line feed
		{
			if (!IsMultiLine())
			{
				return;
			}

			// Insert a hard line break
			character = '\n';
		}

		if (character == 0x8)   // VK_BACKSPACE
			return;

		// Windows turns a Ctrl shortcut into a WM_CHAR carrying a C0 control character right
		// after the key down which already handled it, so Ctrl+V would append a 0x16 to the very
		// text it just pasted. Control characters are not text and must never reach the field.
		// Tab and line break got their meaning assigned above and are let through here.
		if ((character < 0x20 && character != '\t' && character != '\n') || character == 0x7F)
		{
			return;
		}

		// Don't insert text inside hyperlinks
		int hyperlinkIndex = FindHyperlinkAtPosition(m_cursor);
		if (hyperlinkIndex >= 0)
		{
			// Move cursor to end of hyperlink before inserting
			UpdateParsedText();
			m_cursor = static_cast<int32>(m_parsedText.hyperlinks[hyperlinkIndex].plainTextEnd);
		}

		// Convert the character to UTF-8 and insert it at the cursor position
		std::string utf8Char;
		utf8::append_codepoint(utf8Char, character);
		if (FilterInput(utf8Char).empty())
		{
			return;
		}

		// For simplicity and reliability, always append to the end when there's no markup
		// This avoids complex text rebuilding issues
		UpdateParsedText();
		
		if (m_parsedText.hyperlinks.empty())
		{
			// No hyperlinks - simple case, work directly with text
			// Compare cursor to raw text length since there are no hyperlinks
			const std::size_t rawTextLength = utf8::length(m_text);
			
			if (m_cursor >= static_cast<int32>(rawTextLength))
			{
				// Append to end
				m_text.append(utf8Char);
			}
			else
			{
				// Insert at byte position corresponding to cursor
				std::size_t bytePos = utf8::byte_index(m_text, m_cursor);
				m_text.insert(bytePos, utf8Char);
			}
		}
		else
		{
			// Complex case with hyperlinks - always append to end to avoid complex issues
			// This ensures consistent behavior and prevents cursor positioning problems
			m_text.append(utf8Char);
		}
		
		// Update cursor to be after the inserted character
		// Always increment by 1 since we inserted 1 character in plain text terms
		m_cursor++;
		
		// Update parsed text after modification
		UpdateParsedText();

		OnTextChanged();
		EnsureCursorVisible();

		m_needsLayout = true;
		m_needsRedraw = true;
	}

	void TextField::OnKeyUp(Key key)
	{
		Frame::OnKeyUp(key);

		abort_emission();
	}

	void TextField::CopyToClipboard()
	{
		UpdateParsedText();
		const std::string& textToCopy = m_masked ? m_text : m_parsedText.plainText;
		Clipboard::SetText(textToCopy);
	}

	void TextField::CutToClipboard()
	{
		UpdateParsedText();
		const std::string& textToCopy = m_masked ? m_text : m_parsedText.plainText;
		if (!Clipboard::SetText(textToCopy))
		{
			return;
		}

		m_text.clear();
		m_cursor = 0;
		OnTextChanged();
		EnsureCursorVisible();
		m_needsLayout = true;
		m_needsRedraw = true;
	}

	void TextField::PasteFromClipboard()
	{
		const auto clipboardText = Clipboard::GetText();
		if (!clipboardText || clipboardText->empty())
		{
			return;
		}

		std::string filteredText;
		filteredText.reserve(clipboardText->size());

		bool previousWasCarriageReturn = false;
		for (std::size_t bytePos = 0; bytePos < clipboardText->size();)
		{
			const std::size_t prevBytePos = bytePos;
			const uint32_t codepoint = utf8::next_codepoint(*clipboardText, bytePos);
			if (bytePos <= prevBytePos)
			{
				++bytePos;
				continue;
			}

			if (codepoint == '\r' || codepoint == '\n')
			{
				// Multi-line fields keep newlines (normalizing \r\n and \r to \n)
				if (IsMultiLine())
				{
					if (codepoint == '\r' || !previousWasCarriageReturn)
					{
						utf8::append_codepoint(filteredText, '\n');
					}
				}

				previousWasCarriageReturn = (codepoint == '\r');
				continue;
			}
			previousWasCarriageReturn = false;

			if (!AcceptsTab() && codepoint == '\t')
			{
				continue;
			}

			if (codepoint == 0)
			{
				continue;
			}

			utf8::append_codepoint(filteredText, codepoint);
		}

		if (filteredText.empty())
		{
			return;
		}

		InsertTextAtCursor(FilterInput(filteredText));
	}

	std::string TextField::FilterInput(const std::string& utf8Text)
	{
		std::size_t remaining = std::numeric_limits<std::size_t>::max();
		if (m_maxLength > 0)
		{
			UpdateParsedText();
			const std::size_t length = utf8::length(m_masked ? m_text : m_parsedText.plainText);
			remaining = length < m_maxLength ? m_maxLength - length : 0;
		}

		std::string accepted;
		for (std::size_t bytePos = 0; bytePos < utf8Text.size() && remaining > 0;)
		{
			const std::size_t startPos = bytePos;
			utf8::next_codepoint(utf8Text, bytePos);
			if (bytePos <= startPos)
			{
				++bytePos;
				continue;
			}

			// UTF-8 never encodes one character inside of another, so searching the bytes is enough.
			const std::string character = utf8Text.substr(startPos, bytePos - startPos);
			if (!m_allowedCharacters.empty() && m_allowedCharacters.find(character) == std::string::npos)
			{
				continue;
			}

			accepted += character;
			--remaining;
		}

		return accepted;
	}

	void TextField::InsertTextAtCursor(const std::string& utf8Text)
	{
		if (utf8Text.empty())
		{
			return;
		}

		UpdateParsedText();

		// Don't insert text in the middle of a hyperlink token.
		const int hyperlinkIndex = FindHyperlinkAtPosition(m_cursor);
		if (hyperlinkIndex >= 0)
		{
			m_cursor = static_cast<int32>(m_parsedText.hyperlinks[hyperlinkIndex].plainTextEnd);
		}

		if (m_parsedText.hyperlinks.empty())
		{
			const std::size_t rawTextLength = utf8::length(m_text);
			if (m_cursor >= static_cast<int32>(rawTextLength))
			{
				m_text.append(utf8Text);
			}
			else
			{
				const std::size_t insertBytePos = utf8::byte_index(m_text, static_cast<std::size_t>(m_cursor));
				m_text.insert(insertBytePos, utf8Text);
			}
		}
		else
		{
			const std::string prefix = RebuildTextForPlainLength(static_cast<std::size_t>(m_cursor));
			const std::string suffix = RebuildTextFromPlainPosition(static_cast<std::size_t>(m_cursor));
			m_text = prefix + utf8Text + suffix;
		}

		m_cursor += static_cast<int32>(utf8::length(utf8Text));
		OnTextChanged();
		EnsureCursorVisible();
		m_needsLayout = true;
		m_needsRedraw = true;
	}

	void TextField::OnInputCaptured()
	{
		m_needsRedraw = true;
	}

	void TextField::OnInputReleased()
	{
		m_needsRedraw = true;
	}

	void TextField::OnTextChanged()
	{
		// Invalidate masked text
		m_maskTextDirty = true;

		// Invalidate parsed text
		m_parsedTextDirty = true;

		// Invalidate the word-wrap line layout
		m_lineCacheDirty = true;

		// Call superclass method
		Frame::OnTextChanged();
	}

	void TextField::UpdateParsedText()
	{
		if (m_parsedTextDirty)
		{
			// Parse the text for hyperlinks and colors
			m_parsedText = ParseTextMarkup(m_text, m_enabledColor.GetARGB());
			m_parsedTextDirty = false;
		}
	}

	void TextField::SetScrollOffset(float offset)
	{
		if (m_scrollOffset != offset)
		{
			m_scrollOffset = offset;
			Invalidate();
		}
	}

	float TextField::GetVisibleTextWidth() const
	{
		return std::max(GetTextAreaRect().GetWidth(), 0.0f);
	}

	const std::string& TextField::GetParsedPlainText() const
	{
		const_cast<TextField*>(this)->UpdateParsedText();
		return m_parsedText.plainText;
	}

	float TextField::GetWrapWidth() const
	{
		// Match the renderer, which insets the frame rect by the text area offsets
		// scaled with the ui scale height.
		return std::max(GetTextAreaRect().GetWidth(), 1.0f);
	}

	const std::vector<TextWrapLine>& TextField::GetLineLayout() const
	{
		const float wrapWidth = GetWrapWidth();
		const float textScale = FrameManager::Get().GetTextScale();

		if (m_lineCacheDirty || wrapWidth != m_lineCacheWidth || textScale != m_lineCacheScale)
		{
			const std::string& text = GetParsedPlainText();

			const FontPtr font = GetFont();
			if (font)
			{
				m_lineCache = ComputeLineBreaks(text, wrapWidth, [&font, textScale](const uint32_t codepoint) -> float
					{
						const FontGlyph* glyph = font->GetGlyphData(codepoint);
						return glyph ? glyph->GetAdvance(textScale) : 0.0f;
					});
			}
			else
			{
				// No font: fall back to a single line spanning the whole text
				m_lineCache.clear();
				TextWrapLine line;
				line.endByte = text.length();
				line.endChar = utf8::length(text);
				m_lineCache.push_back(line);
			}

			m_lineCacheDirty = false;
			m_lineCacheWidth = wrapWidth;
			m_lineCacheScale = textScale;
		}

		return m_lineCache;
	}

	TextCaretLocation TextField::GetCaretLineColumn() const
	{
		return mmo::GetCaretLocation(GetLineLayout(), static_cast<std::size_t>(std::max(m_cursor, 0)));
	}

	float TextField::GetCaretPixelX() const
	{
		const auto& lines = GetLineLayout();
		const TextCaretLocation location = GetCaretLineColumn();

		const FontPtr font = GetFont();
		if (!font || location.line >= lines.size())
		{
			return 0.0f;
		}

		const float textScale = FrameManager::Get().GetTextScale();
		const TextWrapLine& line = lines[location.line];
		const std::string& text = GetParsedPlainText();

		float x = 0.0f;
		std::size_t column = 0;

		for (std::size_t byteIndex = line.startByte; byteIndex < line.endByte && byteIndex < text.length() && column < location.column;)
		{
			std::size_t iterations = 1;
			uint32_t codepoint;

			if (text[byteIndex] == '\t')
			{
				codepoint = ' ';
				iterations = 4;
				byteIndex++;
			}
			else
			{
				const std::size_t startPos = byteIndex;
				codepoint = utf8::next_codepoint(text, byteIndex);
				if (codepoint == 0 && startPos < byteIndex)
				{
					continue;
				}
			}

			if (const FontGlyph* glyph = font->GetGlyphData(codepoint))
			{
				x += glyph->GetAdvance(textScale) * static_cast<float>(iterations);
			}

			column++;
		}

		return x;
	}

	void TextField::EnsureCursorVisible()
	{
		if (IsMultiLine())
		{
			const FontPtr font = GetFont();
			if (!font)
			{
				return;
			}

			const float textScale = FrameManager::Get().GetTextScale();
			const float lineHeight = font->GetHeight(textScale);
			if (lineHeight <= 0.0f)
			{
				return;
			}

			const float uiScale = FrameManager::Get().GetUIScaleSize().height;
			const float visibleHeight = GetAbsoluteFrameRect().GetHeight() -
				(m_textAreaOffset.top + m_textAreaOffset.bottom) * uiScale;

			// Scroll in whole lines so rendered lines never cross the frame border
			// (the geometry buffer has no clipping support).
			const auto visibleLines = std::max<std::size_t>(1, static_cast<std::size_t>(visibleHeight / lineHeight));
			const std::size_t caretLine = GetCaretLineColumn().line;

			std::size_t firstVisibleLine = static_cast<std::size_t>(m_vertScrollOffset / lineHeight + 0.5f);
			if (caretLine < firstVisibleLine)
			{
				firstVisibleLine = caretLine;
			}
			else if (caretLine >= firstVisibleLine + visibleLines)
			{
				firstVisibleLine = caretLine - visibleLines + 1;
			}

			m_vertScrollOffset = static_cast<float>(firstVisibleLine) * lineHeight;
			m_scrollOffset = 0.0f;

			Invalidate();
			return;
		}

		const float cursorPixelPos = GetCaretPixelOffset(FrameManager::Get().GetTextScale());
		const float visibleWidth = GetVisibleTextWidth();
		
		// If cursor is to the left of visible area
		if (cursorPixelPos < m_scrollOffset)
		{
			m_scrollOffset = cursorPixelPos;
		}
		// If cursor is to the right of visible area
		else if (cursorPixelPos > m_scrollOffset + visibleWidth)
		{
			m_scrollOffset = cursorPixelPos - visibleWidth;
		}
		
		// Ensure scroll offset doesn't go negative
		if (m_scrollOffset < 0.0f)
		{
			m_scrollOffset = 0.0f;
		}
		
		Invalidate();
	}

	int TextField::FindHyperlinkAtPosition(std::size_t cursorPos)
	{
		UpdateParsedText();
		
		for (int i = 0; i < static_cast<int>(m_parsedText.hyperlinks.size()); ++i)
		{
			const auto& hyperlink = m_parsedText.hyperlinks[i];
			// Use < for plainTextEnd because it represents the position after the last character
			if (cursorPos >= hyperlink.plainTextStart && cursorPos < hyperlink.plainTextEnd)
			{
				return i;
			}
		}
		return -1;
	}

	void TextField::DeleteHyperlink(int hyperlinkIndex)
	{
		UpdateParsedText();
		
		if (hyperlinkIndex >= 0 && hyperlinkIndex < static_cast<int>(m_parsedText.hyperlinks.size()))
		{
			const auto& hyperlink = m_parsedText.hyperlinks[hyperlinkIndex];
			
			// Store the cursor position we want to end up at (start of where hyperlink was)
			int32 newCursorPos = static_cast<int32>(hyperlink.plainTextStart);
			
			// Remove the entire hyperlink markup from the raw text
			// Use the raw text positions (startIndex/endIndex) not the plain text positions
			std::size_t startByte = hyperlink.startIndex;
			std::size_t endByte = hyperlink.endIndex + 1; // +1 to include the closing character
			
			// Make sure we don't go out of bounds
			if (endByte > m_text.length())
			{
				endByte = m_text.length();
			}
			
			// Remove the hyperlink markup
			m_text.erase(startByte, endByte - startByte);
			
			// Update cursor position to the start of where the hyperlink was (in plain text coordinates)
			m_cursor = newCursorPos;
			
			// Mark for re-parsing and notify of text change
			m_parsedTextDirty = true;
			OnTextChanged();
			
			// Force a re-parse to ensure consistency for subsequent operations
			UpdateParsedText();
		}
	}

	void TextField::PopulateGeometryBuffer()
	{
		// TextField uses TextFieldRenderer for rendering, not this method
		// Call base implementation for any background/border rendering
		Frame::PopulateGeometryBuffer();
	}

	void TextField::OnMaskedPropChanged(const Property& property)
	{
		SetTextMasked(property.GetBoolValue());
	}

	void TextField::OnAcceptTabChanged(const Property& property)
	{
		SetAcceptsTab(property.GetBoolValue());
	}

	void TextField::OnMultiLinePropChanged(const Property& property)
	{
		SetMultiLine(property.GetBoolValue());
	}

	void TextField::OnMaxLengthPropChanged(const Property& property)
	{
		SetMaxLength(static_cast<uint32>(std::max(0, std::atoi(property.GetValue().c_str()))));
	}

	void TextField::OnAllowedCharactersPropChanged(const Property& property)
	{
		SetAllowedCharacters(property.GetValue());
	}

	void TextField::OnEnabledTextColorChanged(const Property& property)
	{
		argb_t argb;

		std::stringstream colorStream;
		colorStream.str(property.GetValue());
		colorStream.clear();
		colorStream >> std::hex >> argb;

		m_enabledColor = argb;

		Invalidate(false);
	}

	void TextField::OnDisabledTextColorChanged(const Property& property)
	{
		argb_t argb;

		std::stringstream colorStream;
		colorStream.str(property.GetValue());
		colorStream.clear();
		colorStream >> std::hex >> argb;

		m_disabledColor = argb;

		Invalidate(false);
	}

	std::size_t TextField::MapPlainToRawPosition(std::size_t plainPos)
	{
		UpdateParsedText();
		
		// If no hyperlinks, positions are the same
		if (m_parsedText.hyperlinks.empty())
		{
			return plainPos;
		}
		
		// Walk through the raw text and track how many plain text characters we've seen
		std::size_t rawPos = 0;
		std::size_t currentPlainPos = 0;
		
		// Process text character by character
		while (rawPos < m_text.length() && currentPlainPos < plainPos)
		{
			// Check if we're at the start of a hyperlink
			bool inHyperlink = false;
			for (const auto& hyperlink : m_parsedText.hyperlinks)
			{
				if (rawPos == hyperlink.startIndex)
				{
					// Skip to the end of this hyperlink in raw text
					rawPos = hyperlink.endIndex + 1;
					// Add the length of the display text to plain position
					currentPlainPos += utf8::length(hyperlink.displayText);
					inHyperlink = true;
					break;
				}
			}
			
			if (!inHyperlink)
			{
				// Regular character - advance both positions
				// Find the end of this UTF-8 character
				std::size_t charEnd = rawPos + 1;
				while (charEnd < m_text.length() && (m_text[charEnd] & 0xC0) == 0x80)
				{
					charEnd++;
				}
				
				rawPos = charEnd;
				currentPlainPos++;
			}
		}
		
		return rawPos;
	}

	std::string TextField::RebuildTextForPlainLength(std::size_t targetPlainLength)
	{
		UpdateParsedText();
		
		std::string result;
		std::size_t currentPlainPos = 0;
		std::size_t rawPos = 0;
		
		// Walk through the raw text and include characters until we reach the target plain length
		while (rawPos < m_text.length() && currentPlainPos < targetPlainLength)
		{
			// Check if we're at the start of a hyperlink
			bool foundHyperlink = false;
			for (const auto& hyperlink : m_parsedText.hyperlinks)
			{
				if (rawPos == hyperlink.startIndex)
				{
					// Include the entire hyperlink if we have room for its display text
					std::size_t hyperlinkDisplayLength = utf8::length(hyperlink.displayText);
					if (currentPlainPos + hyperlinkDisplayLength <= targetPlainLength)
					{
						// Include the entire hyperlink markup
						result.append(m_text, hyperlink.startIndex, hyperlink.endIndex - hyperlink.startIndex + 1);
						rawPos = hyperlink.endIndex + 1;
						currentPlainPos += hyperlinkDisplayLength;
					}
					else
					{
						// Not enough room for the entire hyperlink, stop here
						return result;
					}
					foundHyperlink = true;
					break;
				}
			}
			
			if (!foundHyperlink)
			{
				// Regular character - include it if we have room
				if (currentPlainPos < targetPlainLength)
				{
					// Find the end of this UTF-8 character
					std::size_t charStart = rawPos;
					std::size_t charEnd = rawPos + 1;
					while (charEnd < m_text.length() && (m_text[charEnd] & 0xC0) == 0x80)
					{
						charEnd++;
					}
					
					// Include this character
					result.append(m_text, charStart, charEnd - charStart);
					rawPos = charEnd;
					currentPlainPos++;
				}
				else
				{
					break;
				}
			}
		}
		
		return result;
	}

	std::string TextField::RebuildTextFromPlainPosition(std::size_t fromPlainPos)
	{
		UpdateParsedText();
		
		std::string result;
		std::size_t currentPlainPos = 0;
		std::size_t rawPos = 0;
		
		// Walk through the raw text until we reach the starting plain position
		while (rawPos < m_text.length() && currentPlainPos < fromPlainPos)
		{
			// Check if we're at the start of a hyperlink
			bool foundHyperlink = false;
			for (const auto& hyperlink : m_parsedText.hyperlinks)
			{
				if (rawPos == hyperlink.startIndex)
				{
					// Skip this hyperlink
					std::size_t hyperlinkDisplayLength = utf8::length(hyperlink.displayText);
					rawPos = hyperlink.endIndex + 1;
					currentPlainPos += hyperlinkDisplayLength;
					foundHyperlink = true;
					break;
				}
			}
			
			if (!foundHyperlink)
			{
				// Regular character - skip it
				std::size_t charEnd = rawPos + 1;
				while (charEnd < m_text.length() && (m_text[charEnd] & 0xC0) == 0x80)
				{
					charEnd++;
				}
				
				rawPos = charEnd;
				currentPlainPos++;
			}
		}
		
		// Now include everything from this point to the end
		if (rawPos < m_text.length())
		{
			result = m_text.substr(rawPos);
		}
		
		return result;
	}
}
