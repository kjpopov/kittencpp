#pragma once
#include "kitten.hpp"
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QTextLayout>
#include <algorithm>
#include <optional>
#include <stdexcept>

namespace reader {
class Document : public QPlainTextEdit {
    // One UTF-8 source offset per Qt cursor position (UTF-16 code unit).
    std::vector<std::size_t> bytes;
    int position(std::size_t byte) const {
        return static_cast<int>(std::lower_bound(bytes.begin(), bytes.end(), byte) - bytes.begin());
    }

    void mousePressEvent(QMouseEvent* event) override {
        QPlainTextEdit::mousePressEvent(event);
        if (event->button() != Qt::LeftButton) return;
        // A caret rounds to the nearest edge. Hit-test the glyph instead so
        // the right half of a final letter still selects the same word.
        auto block = textCursor().block();
        auto point = event->position() - contentOffset() - blockBoundingGeometry(block).topLeft();
        auto layout = block.layout();
        for (int i = 0; i < layout->lineCount(); ++i) {
            auto line = layout->lineAt(i);
            if (!line.naturalTextRect().contains(point)) continue;
            int index = block.position() + line.xToCursor(point.x(), QTextLine::CursorOnCharacter);
            if (index >= 0 && std::size_t(index) < bytes.size() && seek) seek(bytes[index]);
            break;
        }
    }

public:
    std::function<void(std::size_t)> seek;
    explicit Document(const std::string& source) {
        auto text = QString::fromStdString(source);
        std::size_t i = source.starts_with("\xef\xbb\xbf") ? 3 : 0;
        if (text.toStdString() != std::string_view(source).substr(i)) throw std::runtime_error("Expected UTF-8 text");
        while (i < source.size()) {
            auto c = static_cast<unsigned char>(source[i]);
            if ((c & 0xc0U) != 0x80) bytes.push_back(i);
            if (c >= 0xf0) bytes.push_back(i);
            if (c == '\r' && source[i + 1] == '\n') ++i;
            ++i;
        }
        bytes.push_back(source.size());
        setReadOnly(true);
        setPlainText(text);
        if (bytes.size() != std::size_t(document()->characterCount()))
            throw std::runtime_error("Unsupported document layout");
        setAccessibleName("Markdown source");
        zoomIn(3);
    }

    void showWord(const std::optional<kitten::Word>& word) {
        if (!word) {
            setExtraSelections({});
            return;
        }
        QTextEdit::ExtraSelection selection;
        selection.cursor = QTextCursor(document());
        selection.cursor.setPosition(position(word->begin_byte));
        setTextCursor(selection.cursor);
        selection.cursor.setPosition(position(word->end_byte), QTextCursor::KeepAnchor);
        selection.format.setBackground(QColor("#ffdb70"));
        selection.format.setForeground(Qt::black);
        setExtraSelections({selection});
    }
};
} // namespace reader
