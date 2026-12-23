// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "frame.h"

#include "text_component.h"
#include "text_wrap.h"
#include "hyperlink.h"


namespace mmo
{
	/// This class inherits the Frame class and extends it by some editable text field logic.
	class TextField
		: public Frame
	{
	public:
		explicit TextField(const std::string& type, const std::string& name);
		virtual ~TextField() = default;

	public:
		virtual void Copy(Frame& other) override;

		/// Determines whether the text that is rendered is masked.
		inline bool IsTextMasked() const { return m_masked; }

		/// Gets the code point to use when rendering the text masked.
		inline std::string::value_type GetMaskCodePoint() const { return m_maskCodePoint; }

		/// Sets whether the text should be masked.
		void SetTextMasked(bool value);

		/// Override SetText to reset scroll offset when text changes
		virtual void SetText(std::string text) override;

		/// Sets whether the text field accepts tabs as text input.
		void SetAcceptsTab(bool value) { m_acceptsTab = value; }

		/// Determines whether the text field accepts tabs as text input.
		bool AcceptsTab() const { return m_acceptsTab; }

		/// Determines whether the text field edits multiple lines with word wrap.
		/// Masked text fields are always single-line.
		bool IsMultiLine() const { return m_multiLine && !m_masked; }

		/// Sets whether the text field edits multiple lines with word wrap.
		void SetMultiLine(bool value);

		/// Sets how many characters (not bytes) the user can enter. Text set by SetText is not cut.
		/// @param value The maximum number of characters, 0 for no limit.
		void SetMaxLength(uint32 value) { m_maxLength = value; }

		/// Gets how many characters the user can enter, 0 if there is no limit.
		uint32 GetMaxLength() const { return m_maxLength; }

		/// Sets the characters the user can enter. Any other typed or pasted character is dropped.
		/// @param value The accepted characters as one UTF-8 string, empty to accept everything.
		void SetAllowedCharacters(std::string value) { m_allowedCharacters = std::move(value); }

		/// Gets the characters the user can enter, empty if everything is accepted.
		const std::string& GetAllowedCharacters() const { return m_allowedCharacters; }

		/// Sets the mask code point to use when rendering the text masked.
		void SetMaskCodePoint(std::string::value_type value);

		/// Pixel distance from the left edge of the text‑area to the caret, after
		/// stripping inline color codes.
		float GetCaretPixelOffset(float uiScale) const;

		/// Logical position in the underlying string (the index the user is editing). Existing accessor - unchanged.
		std::size_t GetCaretIndex() const { return m_caretIndex; }

		/// 
		virtual const std::string& GetVisualText() const override;

		/// Tries to find the cursor position based on the given position in pixels, relative to the
		/// frame's top left corner with the scroll offsets already added (as OnMouseDown passes it).
		int32 GetCursorAt(const Point& position);

		inline HorizontalAlignment GetHorzAlignmnet() const { return m_horzAlign; }
		inline VerticalAlignment GetVertAlignment() const { return m_vertAlign; }
		inline const Color& GetEnabledTextColor() const { return m_enabledColor; }
		inline const Color& GetDisabledTextColor() const { return m_disabledColor; }
		void SetHorzAlignment(HorizontalAlignment value);
		void SetVertAlignment(VerticalAlignment value);
		void SetEnabledTextColor(const Color& value);
		void SetDisabledTextColor(const Color& value);
		/// Sets the text area insets (left, top, right, bottom) in UI units, measured from the frame edges.
		void SetTextAreaOffset(const Rect& offset);
		/// Gets the text area insets in UI units, as set by SetTextAreaOffset.
		const Rect& GetTextAreaOffset() const { return m_textAreaOffset; }
		/// Gets the text area insets converted to screen pixels at the current UI scale. Every caret,
		/// click and scroll calculation works in pixels, so they all go through this one conversion.
		Rect GetScaledTextAreaOffset() const;
		/// Gets the absolute screen rectangle the text is laid out in: the frame rectangle inset by the
		/// scaled text area offsets. Text is drawn from its left edge, the caret is placed relative to it.
		Rect GetTextAreaRect() const;
		/// Gets the caret's x distance in pixels from the left edge of the text area (GetTextAreaRect),
		/// before horizontal scrolling. Does not include the text area offset itself.
		float GetCursorOffset() const;

		/// Sets the horizontal scroll offset for text display
		void SetScrollOffset(float offset);
		/// Gets the current horizontal scroll offset
		float GetScrollOffset() const { return m_scrollOffset; }
		/// Ensures the cursor is visible by adjusting scroll offset
		void EnsureCursorVisible();
		/// Gets the visible width available for text in pixels (the width of GetTextAreaRect).
		float GetVisibleTextWidth() const;
		/// Gets the parsed plain text (hyperlinks show as display text only)
		const std::string& GetParsedPlainText() const;

		/// Gets the cached word-wrap line layout of the plain text (multi-line mode).
		/// Recomputes the cache if the text, wrap width or text scale changed.
		const std::vector<TextWrapLine>& GetLineLayout() const;
		/// Gets the caret position as visual line and column (multi-line mode).
		TextCaretLocation GetCaretLineColumn() const;
		/// Gets the pixel x offset of the caret within its visual line (multi-line mode).
		float GetCaretPixelX() const;
		/// Gets the vertical scroll offset in pixels (multi-line mode).
		float GetVerticalScrollOffset() const { return m_vertScrollOffset; }


	public:
		virtual bool OnMouseDown(MouseButton button, int32 buttons, const Point& position) override;
		virtual bool OnMouseUp(MouseButton button, int32 buttons, const Point& position) override;
		virtual void OnKeyDown(Key key) override;
		virtual void OnKeyChar(uint16 codepoint) override;
		virtual void OnKeyUp(Key key) override;
		virtual void OnInputCaptured() override;
		virtual void OnInputReleased() override;

		/// A text field inserts typed characters into its text, so it owns every typed key
		/// while it captures the keyboard.
		virtual bool AcceptsTextInput() const override { return true; }

	protected:
		/// Executed when the text was changed.
		virtual void OnTextChanged() override;
		/// Override to handle hyperlink rendering and clipping
		virtual void PopulateGeometryBuffer() override;

	private:
		void CopyToClipboard();
		void CutToClipboard();
		void PasteFromClipboard();
		void InsertTextAtCursor(const std::string& utf8Text);
		/// Gets the part of the entered text the field takes: only allowed characters, and only as many
		/// as still fit into the maximum length.
		std::string FilterInput(const std::string& utf8Text);

		///
		void OnMaskedPropChanged(const Property& property);
		void OnAcceptTabChanged(const Property& property);
		void OnMultiLinePropChanged(const Property& property);
		void OnMaxLengthPropChanged(const Property& property);
		void OnAllowedCharactersPropChanged(const Property& property);
		void OnEnabledTextColorChanged(const Property& property);
		void OnDisabledTextColorChanged(const Property& property);

		/// Finds the hyperlink token at the given cursor position
		int FindHyperlinkAtPosition(std::size_t cursorPos);
		/// Deletes the hyperlink at the given index
		void DeleteHyperlink(int hyperlinkIndex);
		/// Updates the parsed text and hyperlinks
		void UpdateParsedText();
		/// Maps a plain text position to a raw text position
		std::size_t MapPlainToRawPosition(std::size_t plainPos);
		/// Rebuilds the raw text to contain only the first N plain text characters
		std::string RebuildTextForPlainLength(std::size_t targetPlainLength);
		/// Rebuilds the raw text from the given plain text position to the end
		std::string RebuildTextFromPlainPosition(std::size_t fromPlainPos);

		/// Gets the pixel width available for word wrapping (frame width minus scaled text area offsets).
		float GetWrapWidth() const;
		/// Moves the caret up or down by the given number of visual lines, clamping the column.
		void MoveCaretLine(int delta);

	private:
		/// Whether the text of this textfield should be masked.
		bool m_masked;
		/// The character that is used when masking characters for rendering.
		std::string::value_type m_maskCodePoint;
		/// Whether the masked text value needs an update.
		mutable bool m_maskTextDirty;
		/// The cached mask text.
		mutable std::string m_maskText;
		/// Cursor index.
		int32 m_cursor;
		/// First half of a UTF-16 surrogate pair typed via OnKeyChar, 0 if none is pending.
		uint16 m_pendingHighSurrogate{ 0 };

		HorizontalAlignment m_horzAlign;

		VerticalAlignment m_vertAlign;

		Color m_enabledColor;
		Color m_disabledColor;

		Rect m_textAreaOffset;

		bool m_acceptsTab;
		std::size_t m_caretIndex{ 0 };  // logical cursor index in m_editBuffer

		/// Horizontal scroll offset for text display
		float m_scrollOffset;
		/// Parsed text with hyperlinks and colors
		ParsedText m_parsedText;
		/// Whether the parsed text needs updating
		mutable bool m_parsedTextDirty;

		/// Maximum number of characters the user can enter, 0 for no limit.
		uint32 m_maxLength{ 0 };
		/// The characters the user can enter (UTF-8), empty for all.
		std::string m_allowedCharacters;

		/// Whether the text field edits multiple lines with word wrap.
		bool m_multiLine{ false };
		/// Vertical scroll offset in pixels (multi-line mode), quantized to whole lines.
		float m_vertScrollOffset{ 0.0f };
		/// Cached word-wrap line layout of the plain text (multi-line mode).
		mutable std::vector<TextWrapLine> m_lineCache;
		/// Whether the line layout cache needs recomputing due to a text change.
		mutable bool m_lineCacheDirty{ true };
		/// Wrap width the line layout cache was computed with.
		mutable float m_lineCacheWidth{ -1.0f };
		/// Text scale the line layout cache was computed with.
		mutable float m_lineCacheScale{ -1.0f };
	};
}
