#include "djing/app/keyboardsheet.h"

#include <QApplication>
#include <QDialog>
#include <QPainter>
#include <QPointer>
#include <QVBoxLayout>
#include <vector>

namespace {

enum Side { Free,
    A,
    B,
    Both };

struct Key {
    const char* name;
    const char* text;
    Side side;
};

// gli stessi comandi di res/keyboard/it_IT.kbd.cfg
const std::vector<std::vector<Key>> kRows = {
        {{"F1", "Velocità −", A}, {"F2", "Velocità +", A}, {"F3", "Sposta ‹", A}, {"F4", "Sposta ›", A}, {"F5", "Velocità −", B}, {"F6", "Velocità +", B}, {"F7", "Sposta ‹", B}, {"F8", "Sposta ›", B}},
        {{"1", "SYNC", A}, {"2", "Loop IN", A}, {"3", "Loop OUT", A}, {"4", "Esci loop", A}, {"5", "Filtro", A}, {"6", "SYNC", B}, {"7", "Loop IN", B}, {"8", "Loop OUT", B}, {"9", "Esci loop", B}, {"0", "Filtro", B}},
        {{"Q", "LOOP", A}, {"W", "Loop ÷2", A}, {"E", "Loop ×2", A}, {"R", "", Free}, {"T", "Cuffia", A}, {"Y", "Cuffia", B}, {"U", "LOOP", B}, {"I", "Loop ÷2", B}, {"O", "Loop ×2", B}, {"P", "Anteprima", Both}},
        {{"A", "Salta ‹", A}, {"S", "Salta ›", A}, {"D", "PLAY", A}, {"F", "CUE", A}, {"G", "Cross. verso A", Both}, {"H", "Cross. verso B", Both}, {"J", "Salta ‹", B}, {"K", "Salta ›", B}, {"L", "PLAY", B}, {"Ò", "CUE", B}},
        {{"<", "Microfono", Both}, {"Z", "Cue 1", A}, {"X", "Cue 2", A}, {"C", "Cue 3", A}, {"V", "Cue 4", A}, {"B", "Togli bassi", A}, {"N", "Togli bassi", B}, {"M", "Cue 1", B}, {",", "Cue 2", B}, {".", "Cue 3", B}, {"-", "Cue 4", B}}};
constexpr double kOffsets[] = {0, 0, 0.4, 0.65, 0.15};

class Sheet : public QWidget {
  public:
    explicit Sheet(QWidget* pParent)
            : QWidget(pParent) {
        setMinimumSize(980, 470);
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), QColor(0x0f, 0x11, 0x14));
        const double unit = (width() - 40) / 11.3;
        const double tall = (height() - 110) / 5.0;
        for (size_t row = 0; row < kRows.size(); ++row) {
            for (size_t i = 0; i < kRows[row].size(); ++i) {
                const Key& key = kRows[row][i];
                // F5 e 6 staccati: metà tastiera per deck
                const double gap = row == 0 && i >= 4 ? 1 : 0;
                const QRectF box(20 + (i + kOffsets[row] + gap) * unit, 16 + row * tall, unit - 7, tall - 8);
                drawKey(&painter, box, key);
            }
        }
        QFont font = painter.font();
        font.setPixelSize(13);
        font.setBold(false);
        painter.setFont(font);
        painter.setPen(QColor(0xc3, 0xc8, 0xd2));
        const QRect notes(20, height() - 88, width() - 40, 80);
        painter.drawText(notes, Qt::AlignLeft | Qt::TextWordWrap, QStringLiteral(
                "Arancione: deck A. Blu: deck B.\n"
                "Maiuscole + ← carica il brano scelto nel deck A, Maiuscole + → nel deck B.\n"
                "Maiuscole + un cue lo cancella.  Maiuscole + D o L mette il CUE dove sei.\n"
                "I tasti non funzionano mentre scrivi in Cerca: premi Invio o tocca un deck per uscire."));
    }

  private:
    static void drawKey(QPainter* pPainter, const QRectF& box, const Key& key) {
        const QColor color = key.side == A ? QColor(0xff, 0xa0, 0x57)
                : key.side == B            ? QColor(0x3f, 0x8c, 0xff)
                : key.side == Both         ? QColor(0xc3, 0xc8, 0xd2)
                                           : QColor(0x3a, 0x3e, 0x47);
        pPainter->setPen(Qt::NoPen);
        pPainter->setBrush(QColor(0x1c, 0x1f, 0x24));
        pPainter->drawRoundedRect(box, 6, 6);
        pPainter->setBrush(color);
        pPainter->drawRoundedRect(QRectF(box.left() + 8, box.bottom() - 4, box.width() - 16, 2), 1, 1);
        QFont font = pPainter->font();
        font.setBold(true);
        font.setPixelSize(17);
        pPainter->setFont(font);
        pPainter->setPen(color);
        const QRectF inner = box.adjusted(8, 5, -4, -7);
        pPainter->drawText(inner, Qt::AlignLeft | Qt::AlignTop, QString::fromUtf8(key.name));
        font.setPixelSize(12);
        pPainter->setFont(font);
        pPainter->setPen(QColor(0xf2, 0xf4, 0xf8));
        pPainter->drawText(inner, Qt::AlignLeft | Qt::AlignBottom | Qt::TextWordWrap, QString::fromUtf8(key.text));
    }
};

} // namespace

namespace djing {

void showKeyboardSheet() {
    static QPointer<QDialog> s_pDialog;
    if (!s_pDialog) {
        s_pDialog = new QDialog(QApplication::activeWindow());
        s_pDialog->setAttribute(Qt::WA_DeleteOnClose);
        s_pDialog->setWindowTitle(QStringLiteral("Djing dalla tastiera"));
        auto* pLayout = new QVBoxLayout(s_pDialog);
        pLayout->setContentsMargins(0, 0, 0, 0);
        pLayout->addWidget(new Sheet(s_pDialog));
    }
    s_pDialog->show();
    s_pDialog->raise();
    s_pDialog->activateWindow();
}

} // namespace djing
