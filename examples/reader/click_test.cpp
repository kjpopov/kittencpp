#include "document.hpp"
#include <QApplication>
#include <QTest>
#include <iostream>

int main(int argc, char** argv) try {
    QApplication app(argc, argv);
    const std::string source = "🍏 Café\r\nPay [**$12.50**](url) now.";
    reader::Document doc(source);
    doc.resize(500, 250);
    doc.show();
    QApplication::processEvents();
    const auto byte = source.find("$12.50");
    doc.showWord(kitten::Word{"$12.50", byte, byte + 6, 0, 600});
    auto selected = doc.extraSelections().first().cursor;
    if (selected.selectedText() != "$12.50") throw std::runtime_error("Incorrect source highlight");
    auto right = doc.cursorRect(selected).center();
    std::optional<std::size_t> clicked;
    doc.seek = [&](std::size_t pos) { clicked = pos; };
    QTest::mouseClick(doc.viewport(), Qt::LeftButton, Qt::NoModifier, right - QPoint(2, 0));
    if (clicked != byte + 5) throw std::runtime_error("Missed the right half of the final digit");
    doc.showWord({});
    if (!doc.extraSelections().empty()) throw std::runtime_error("Highlight remained after stop");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
