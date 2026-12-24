#include "document.hpp"
#include "playback.hpp"
#include <QApplication>
#include <QAudioSink>
#include <QFile>
#include <QLabel>
#include <QMediaDevices>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <iostream>

namespace {
std::string read(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open document");
    auto data = file.read(kitten::max_input_bytes + 1);
    if (file.error() != QFileDevice::NoError || data.isEmpty() || data.size() > qsizetype(kitten::max_input_bytes))
        throw std::runtime_error("Expected a nonempty document up to 1 MiB");
    return data.toStdString();
}

QAudioFormat format() {
    QAudioFormat audio;
    audio.setSampleRate(kitten::sample_rate);
    audio.setChannelCount(1);
    audio.setSampleFormat(QAudioFormat::Float);
    if (!QMediaDevices::defaultAudioOutput().isFormatSupported(audio))
        throw std::runtime_error("The default audio device must support 24 kHz mono float");
    return audio;
}

class Reader : public QWidget {
    reader::Document document;
    reader::Playback player;
    QAudioSink sink{format()};
    QIODevice* output = nullptr;
    QTimer timer;
    QLabel status{"Click a word to read from there."};
    std::size_t sent = 0, played = 0;
    std::optional<std::size_t> active;

    void clearAudio() {
        timer.stop();
        sink.reset();
        output = nullptr;
        sent = played = 0;
        active.reset();
        document.showWord({});
    }

    void stop(const QString& message) {
        clearAudio();
        player.stop();
        status.setText(message);
    }

    void seek(std::size_t byte) try {
        clearAudio();
        status.setText(player.seek(byte) ? "Replaying" : "Preparing speech…");
        timer.start();
        tick();
    } catch (const std::exception& e) {
        stop(QString::fromUtf8(e.what()));
    }

    void tick() try {
        if (output) {
            if (sink.state() == QAudio::StoppedState) throw std::runtime_error("Audio output stopped");
            // Wall time includes stalls. Only advance for samples consumed by Qt.
            auto consumed = std::size_t(std::max<qint64>(0, sink.processedUSecs()) * kitten::sample_rate / 1000000);
            auto next = sink.state() == QAudio::IdleState ? sent : std::clamp(consumed, played, sent);
            player.advance(next - played);
            played = next;
        }
        if (player.done()) return stop("Finished");
        auto pending = player.pending(sent - played);
        if (!pending.empty()) {
            if (!output) {
                output = sink.start();
                if (!output) throw std::runtime_error("Cannot open audio output");
            }
            auto count = std::min<qint64>(sink.bytesFree(), qint64(pending.size_bytes()));
            if (count < 0) throw std::runtime_error("Invalid audio buffer size");
            auto written = output->write(reinterpret_cast<const char*>(pending.data()), count);
            if (written < 0 || written % sizeof(float)) throw std::runtime_error("Audio write failed");
            sent += std::size_t(written) / sizeof(float);
        }
        status.setText(played == sent ? "Buffering…" : "Reading · Eleanor");
        auto word = player.highlight();
        std::optional<std::size_t> byte;
        if (word) byte = word->begin_byte;
        if (byte != active) {
            document.showWord(word);
            active = byte;
        }
    } catch (const std::exception& e) {
        stop(QString::fromUtf8(e.what()));
    }

public:
    Reader(kitten::Engine& engine, std::string text) : document(text), player(engine, std::move(text)) {
        setWindowTitle("kittencpp · Reader");
        resize(720, 500);
        auto layout = new QVBoxLayout(this);
        auto controls = new QHBoxLayout;
        auto start = new QPushButton("Read from start");
        auto halt = new QPushButton("Stop");
        status.setTextFormat(Qt::PlainText);
        controls->addWidget(start);
        controls->addWidget(halt);
        controls->addWidget(&status, 1);
        layout->addLayout(controls);
        layout->addWidget(&document);
        sink.setBufferSize(sink.format().bytesForDuration(100000));
        timer.setInterval(10);
        connect(&timer, &QTimer::timeout, this, &Reader::tick);
        connect(start, &QPushButton::clicked, this, [this] { seek(0); });
        connect(halt, &QPushButton::clicked, this, [this] { stop("Stopped"); });
        document.seek = [this](std::size_t byte) { seek(byte); };
    }
};
} // namespace

int main(int argc, char** argv) try {
    QApplication app(argc, argv);
    auto args = app.arguments();
    if (args.size() != 3) throw std::runtime_error("Usage: kitten_reader MODEL_DIR DOCUMENT.md");
    auto text = read(args.at(2));
    kitten::Engine engine(args.at(1).toStdString());
    Reader reader(engine, std::move(text));
    reader.show();
    return app.exec();
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
