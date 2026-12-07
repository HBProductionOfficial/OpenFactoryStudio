#include "shell/dialogs/OptimizeComparePane.h"

#include "core/actions/ActionRegistry.h"
#include "core/anims/AirEdits.h"
#include "core/app/AppContext.h"
#include "core/audio/SoundPlayer.h"
#include "core/code/LineDiff.h"
#include "core/editors/EditorInfo.h"
#include "core/project/Project.h"
#include "core/project/ProjectSearch.h"
#include "core/settings/Config.h"
#include "core/sounds/SoundDocument.h"
#include "core/sounds/SoundFile.h"
#include "core/sprites/QtImages.h"
#include "core/sprites/SpriteEdits.h"
#include "core/sprites/SpriteFile.h"
#include "core/widgets/GraphicsView.h"
#include "core/widgets/PaletteWidget.h"
#include "core/widgets/WaveformView.h"
#include "shell/dialogs/AnimationPlayer.h"

#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSet>
#include <QTextBlock>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>
#include <memory>

namespace OFS {

namespace {

using Kind = OptimizeItem::Kind;

constexpr int MarkAlpha = 90;
constexpr int Context = 3;     // lines shown around a change
constexpr int CardWidth = 220; // the narrowest a card gets before the row scrolls
constexpr int ViewHeight = 200;

QChar commentFor(const QString& path)
{
    return path.endsWith(QLatin1String(".zss"), Qt::CaseInsensitive) ? QLatin1Char('#') : QLatin1Char(';');
}

bool isSprite(Kind kind)
{
    return kind == Kind::Sprite || kind == Kind::SharedPicture || kind == Kind::Border;
}

bool isPalette(Kind kind)
{
    return kind == Kind::Palette || kind == Kind::SameColors;
}

bool isSound(Kind kind)
{
    return kind == Kind::Sound || kind == Kind::MonoSound || kind == Kind::SameSound;
}

bool isAnimation(Kind kind)
{
    return kind == Kind::Animation || kind == Kind::SameFrames || kind == Kind::CommentedAnimation ||
           kind == Kind::RepeatedBoxes;
}

bool isEdit(Kind kind)
{
    return kind == Kind::CommentedAnimation || kind == Kind::RepeatedBoxes || kind == Kind::CommentedCode;
}

QString paletteId(const SpriteEntry& sprite)
{
    return sprite.palette
               ? QStringLiteral("%1,%2").arg(sprite.palette->palette.group).arg(sprite.palette->palette.number)
               : QString();
}

QString bold(const QString& text, bool on)
{
    return on ? QStringLiteral("<b>%1</b>").arg(text.toHtmlEscaped()) : text.toHtmlEscaped();
}

void mark(QPlainTextEdit* edit, const QList<std::pair<int, QColor>>& lines)
{
    QList<QTextEdit::ExtraSelection> selections;
    for (const auto& [line, color] : lines) {
        if (line < 0 || line >= edit->document()->blockCount())
            continue;
        QTextEdit::ExtraSelection selection;
        selection.cursor = QTextCursor(edit->document()->findBlockByNumber(line));
        selection.format.setBackground(color);
        selection.format.setProperty(QTextFormat::FullWidthSelection, true);
        selections << selection;
    }
    edit->setExtraSelections(selections);
}

void appendInfo(QLabel* info, const QString& html)
{
    if (html.isEmpty() || !info)
        return;
    info->setText(info->text().isEmpty() ? html : info->text() + QStringLiteral("<br>") + html);
}

QPlainTextEdit* codeView(const QStringList& lines)
{
    auto* edit = new QPlainTextEdit;
    edit->setReadOnly(true);
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    edit->setPlainText(lines.join(QLatin1Char('\n')));
    return edit;
}

std::optional<AirAnimation> animationAt(Project* project, const QString& path, int position)
{
    const AirDocument doc = AirDocument::parse(ProjectSearch::fileText({project}, path).split(QLatin1Char('\n')));
    if (position < 0 || position >= doc.count())
        return std::nullopt;
    return doc.animations().at(position);
}

QStringList blockAt(Project* project, const QString& path, int position, int length, Kind kind)
{
    const QStringList lines = ProjectSearch::fileText({project}, path).split(QLatin1Char('\n'));
    if (kind == Kind::Animation || kind == Kind::SameFrames)
        return AirEdits::animationText(lines, position);
    QStringList block = lines.mid(position, length);
    while (!block.isEmpty() && block.last().trimmed().isEmpty())
        block.removeLast();
    return block;
}

} // namespace

OptimizeComparePane::OptimizeComparePane(AppContext* context, QWidget* parent)
    : QWidget(parent)
    , m_context(context)
{
    m_title = new QLabel(this);
    m_title->setObjectName(QStringLiteral("optimizeTitle"));
    QFont titleFont = m_title->font();
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_codeButton = new QPushButton(tr("Show code"), this);
    m_codeButton->setObjectName(QStringLiteral("optimizeShowCode"));
    m_codeButton->setCheckable(true);
    connect(m_codeButton, &QPushButton::toggled, this, [this](bool code) {
        m_codeButton->setText(code ? tr("Show animation") : tr("Show code"));
        if (m_item) {
            const OptimizeItem item = *m_item;
            showItem(m_project, &item);
        }
    });
    m_check = new QLabel(this);
    m_check->setObjectName(QStringLiteral("optimizeCheck"));
    m_check->setWordWrap(true);

    m_cards = new QWidget;
    m_grid = new QGridLayout(m_cards);
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setRowStretch(1, 1);
    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("optimizeCards"));
    m_scroll->setWidget(m_cards);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_staysGroup = new QButtonGroup(this);
    connect(m_staysGroup, &QButtonGroup::idClicked, this, &OptimizeComparePane::chooseStays);

    m_takeAxis = new QCheckBox(this);
    m_takeAxis->setObjectName(QStringLiteral("optimizeTakeAxis"));
    m_takePalette = new QCheckBox(this);
    m_takePalette->setObjectName(QStringLiteral("optimizeTakePalette"));
    m_withSprites = new QCheckBox(this);
    m_withSprites->setObjectName(QStringLiteral("optimizeWithSprites"));
    connect(m_withSprites, &QCheckBox::toggled, this, [this](bool on) {
        if (m_item)
            m_item->withSprites = on;
        Q_EMIT withSpritesChanged(on);
    });
    connect(m_takeAxis, &QCheckBox::toggled, this, &OptimizeComparePane::takesEdited);
    connect(m_takePalette, &QCheckBox::toggled, this, &OptimizeComparePane::takesEdited);

    auto* titleRow = new QHBoxLayout;
    titleRow->addWidget(m_title, 1);
    titleRow->addWidget(m_codeButton);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(titleRow);
    layout->addWidget(m_check);
    layout->addWidget(m_scroll, 1);
    layout->addWidget(m_withSprites);
    layout->addWidget(m_takeAxis);
    layout->addWidget(m_takePalette);
    showItem(nullptr, nullptr);
}

void OptimizeComparePane::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    fitViews();
}

void OptimizeComparePane::clearCards()
{
    if (m_player)
        m_player->stop();
    m_views.clear();
    m_players.clear();
    for (QAbstractButton* button : m_staysGroup->buttons())
        m_staysGroup->removeButton(button);
    // Out of the pane at once, so nothing finds the old cards by name, and deleted once their signals are done.
    while (QLayoutItem* child = m_grid->takeAt(0)) {
        if (QWidget* widget = child->widget()) {
            widget->hide();
            widget->setParent(nullptr);
            widget->deleteLater();
        }
        delete child;
    }
    for (int c = 0; c < m_columns; ++c)
        m_grid->setColumnStretch(c, 0);
    m_columns = 0;
}

void OptimizeComparePane::fitViews()
{
    for (const QPointer<GraphicsView>& view : std::as_const(m_views)) {
        if (view)
            view->zoomFit();
    }
    for (const QPointer<AnimationPlayer>& player : std::as_const(m_players)) {
        if (player)
            player->fit();
    }
    for (WaveformView* wave : m_cards->findChildren<WaveformView*>())
        wave->zoomFit();
}

QList<OptimizeComparePane::Place> OptimizeComparePane::places(const OptimizeItem& item) const
{
    QList<Place> out;
    const QString file = QFileInfo(item.filePath).fileName();
    if (item.isGroup()) {
        for (int i = 0; i < item.copies.size(); ++i) {
            const OptimizeCopy& copy = item.copies.at(i);
            Place place{copy.filePath, copy.position, copy.length, {}, copy.mustStay};
            switch (item.kind) {
            case Kind::Sprite:
            case Kind::Sound:
                place.title = tr("Index %1").arg(copy.position);
                break;
            case Kind::Animation:
                place.title = tr("Copy %1").arg(i + 1);
                break;
            case Kind::State:
                place.title = tr("%1, line %2").arg(QFileInfo(copy.filePath).fileName()).arg(copy.position + 1);
                break;
            case Kind::SameFrames:
                place.title = tr("Animation %1").arg(copy.number);
                break;
            case Kind::SameSound:
                place.title = tr("Sound %1,%2").arg(copy.number).arg(copy.index);
                break;
            default:
                place.title = tr("Palette %1,%2").arg(copy.number).arg(copy.index);
                break;
            }
            out << place;
        }
        return out;
    }
    if (item.kind == Kind::SharedPicture)
        out << Place{
            item.usedFilePath, item.usedPosition, 0, tr("Index %1, keeps its picture").arg(item.usedPosition), {}};
    Place place{item.filePath, item.position, item.length, {}, {}};
    if (isSprite(item.kind) || isSound(item.kind) || isPalette(item.kind))
        place.title = tr("%1, index %2").arg(file, QString::number(item.position));
    else if (item.kind == Kind::File)
        place.title = item.name;
    else if (isAnimation(item.kind))
        place.title = file;
    else
        place.title = tr("%1, line %2").arg(file, QString::number(item.position + 1));
    out << place;
    return out;
}

OptimizeComparePane::Card OptimizeComparePane::addCard(const Place& place, int copy, QWidget* view)
{
    const int column = m_columns++;
    auto* header = new QWidget;
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    QString title = place.title;
    if (copy >= 0 && m_item) {
        auto* stays = new QRadioButton(tr("Stays"));
        stays->setObjectName(QStringLiteral("optimizeStays%1").arg(column));
        stays->setChecked(copy == m_item->stays);
        // A copy after one that must stay can't stay: the engine would still use the one before it.
        stays->setEnabled(m_item->canStay(copy));
        m_staysGroup->addButton(stays, copy);
        headerLayout->addWidget(stays);
        if (copy != m_item->stays)
            title = place.mustStay.isEmpty() ? tr("%1 (goes)").arg(title) : tr("%1 (must stay)").arg(title);
    }
    auto* label = new QLabel(title);
    label->setObjectName(QStringLiteral("optimizeCardTitle%1").arg(column));
    headerLayout->addWidget(label, 1);
    m_grid->addWidget(header, 0, column);
    header->show();
    if (view) {
        view->setMinimumSize(CardWidth, ViewHeight);
        m_grid->addWidget(view, 1, column);
        view->show();
    }
    Card card;
    card.column = column;
    card.info = new QLabel;
    card.info->setObjectName(QStringLiteral("optimizeInfo%1").arg(column));
    card.info->setWordWrap(true);
    card.info->setTextFormat(Qt::RichText);
    card.info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    if (!place.mustStay.isEmpty())
        card.info->setText(bold(place.mustStay, false));
    m_grid->addWidget(card.info, 2, column, Qt::AlignTop);
    card.info->show();
    auto* buttons = new QWidget;
    card.buttons = new QHBoxLayout(buttons);
    card.buttons->setContentsMargins(0, 0, 0, 0);
    card.buttons->addStretch();
    m_grid->addWidget(buttons, 3, column);
    buttons->show();
    m_grid->setColumnStretch(column, 1);
    return card;
}

QToolButton* OptimizeComparePane::addButton(const Card& card, const QString& action, const QString& tip,
                                            const QString& name)
{
    auto* button = new QToolButton;
    button->setObjectName(name.arg(card.column));
    button->setAutoRaise(true);
    button->setToolTip(tip);
    const QAction* source = m_context ? m_context->actions().action(action) : nullptr;
    if (source && !source->icon().isNull())
        button->setIcon(source->icon());
    else
        button->setText(tip);
    card.buttons->insertWidget(card.buttons->count() - 1, button);
    button->show();
    return button;
}

void OptimizeComparePane::showItem(Project* project, const OptimizeItem* item)
{
    clearCards();
    m_project = project;
    m_item = item ? std::optional<OptimizeItem>(*item) : std::nullopt;
    m_codeButton->setVisible(project && item && isAnimation(item->kind));
    m_takeAxis->hide();
    m_takePalette->hide();
    m_withSprites->hide();
    m_check->setText(item ? tr("Reason: %1").arg(item->note) : QString());
    if (item && !item->freed.isEmpty()) {
        int own = 0;
        for (const OptimizeFreed& sprite : item->freed)
            own += sprite.alsoShownBy.isEmpty() ? 1 : 0;
        const QSignalBlocker blocker(m_withSprites);
        m_withSprites->setText(tr("Also remove its sprites: %1").arg(item->freed.size()));
        m_withSprites->setToolTip(own < item->freed.size()
                                      ? tr("Sprites other unused animations show too go when those go as well: %1")
                                            .arg(item->freed.size() - own)
                                      : QString());
        m_withSprites->setChecked(item->withSprites);
        m_withSprites->show();
    }
    if (!project || !item) {
        m_title->setText(tr("Pick an item to see it here."));
        return;
    }
    if (isSprite(item->kind))
        m_title->setText(tr("Sprite %1,%2").arg(item->number).arg(item->index));
    else if (isPalette(item->kind))
        m_title->setText(tr("Palette %1,%2").arg(item->number).arg(item->index));
    else if (isSound(item->kind))
        m_title->setText(tr("Sound %1,%2").arg(item->number).arg(item->index));
    else if (item->kind == Kind::State)
        m_title->setText(tr("State %1").arg(item->number));
    else if (item->kind == Kind::Command)
        m_title->setText(tr("Command \"%1\"").arg(item->name));
    else if (item->kind == Kind::Controller || item->kind == Kind::CommentedCode)
        m_title->setText(item->name.startsWith(QLatin1Char('[')) ? item->name : QStringLiteral("[%1]").arg(item->name));
    else if (item->kind == Kind::File)
        m_title->setText(item->name);
    else
        m_title->setText(tr("Animation %1").arg(item->number));

    if (isAnimation(item->kind) && !m_codeButton->isChecked())
        showAnimations(project, *item);
    else if (isEdit(item->kind))
        showEdit(project, *item);
    else if (isSprite(item->kind))
        showSprites(project, *item);
    else if (isPalette(item->kind))
        showPalettes(project, *item);
    else if (isSound(item->kind))
        showSounds(project, *item);
    else if (item->kind == Kind::File)
        showFile(*item);
    else
        showCode(project, *item);
    showTakes(project, *item);
    QTimer::singleShot(0, this, &OptimizeComparePane::fitViews);
}

void OptimizeComparePane::showSprites(Project* project, const OptimizeItem& item)
{
    const QList<Place> all = places(item);
    SpriteFile* file = project->spriteFile(item.filePath, EditorId::Sprites);
    const SpriteDocument* doc = file ? &file->document() : nullptr;
    const int count = doc ? doc->spriteCount() : 0;
    const auto valid = [count](const Place& p) {
        return p.position >= 0 && p.position < count;
    };
    const Place& first = all.first();
    bool sizes = false;
    bool axes = false;
    bool palettes = false;
    for (const Place& p : all) {
        if (!doc || !valid(p) || !valid(first))
            continue;
        const SpriteEntry& a = doc->sprites().at(first.position);
        const SpriteEntry& b = doc->sprites().at(p.position);
        sizes = sizes || a.width() != b.width() || a.height() != b.height();
        axes = axes || a.header.axisX != b.header.axisX || a.header.axisY != b.header.axisY;
        palettes = palettes || (doc->version() != Formats::SffVersion::V1 && paletteId(a) != paletteId(b));
    }
    for (int i = 0; i < all.size(); ++i) {
        const Place& place = all.at(i);
        auto* view = new GraphicsView;
        view->setObjectName(QStringLiteral("optimizeSprite%1").arg(m_columns));
        if (m_context)
            view->applyGraphicsSettings(m_context->config());
        view->setRulersVisible(false);
        const Card card = addCard(place, item.isGroup() ? i : -1, view);
        if (!doc || !valid(place)) {
            appendInfo(card.info, tr("It can't be read.").toHtmlEscaped());
            continue;
        }
        const SpriteEntry& sprite = doc->sprites().at(place.position);
        const QImage image = toQImage(doc->imageRgba(place.position));
        const QPoint topLeft(-sprite.header.axisX, -sprite.header.axisY);
        view->setImages({GraphicsView::Image{image, topLeft, 1.0, false, {}, {}, {}}});
        view->setFitArea(QRectF(topLeft, image.size()).adjusted(-4, -4, 4, 4));
        m_views << view;
        if (item.kind == Kind::Border) {
            view->setFrames({GraphicsView::Frame{QRectF(item.area.translated(topLeft)),
                                                 palette().color(QPalette::Highlight), true, false}});
            appendInfo(card.info, tr("%1 x %2 becomes %3 x %4")
                                      .arg(sprite.width())
                                      .arg(sprite.height())
                                      .arg(item.area.width())
                                      .arg(item.area.height())
                                      .toHtmlEscaped());
            continue;
        }
        if (i == 0 || !valid(first))
            continue;
        const SpriteEntry& a = doc->sprites().at(first.position);
        QStringList fields;
        if (!SpriteEdits::samePicture(*doc, first.position, place.position))
            fields << bold(tr("other picture"), true);
        if (a.width() != sprite.width() || a.height() != sprite.height())
            fields << bold(tr("%1 x %2").arg(sprite.width()).arg(sprite.height()), true);
        if (a.header.axisX != sprite.header.axisX || a.header.axisY != sprite.header.axisY)
            fields << bold(tr("axis %1,%2").arg(sprite.header.axisX).arg(sprite.header.axisY), true);
        if (doc->version() != Formats::SffVersion::V1 && paletteId(a) != paletteId(sprite))
            fields << bold(tr("palette %1").arg(paletteId(sprite)), true);
        appendInfo(card.info, fields.isEmpty() ? tr("Same").toHtmlEscaped() : fields.join(QStringLiteral(", ")));
    }
    if (doc && valid(first) && all.size() > 1 && (sizes || axes || palettes)) {
        const SpriteEntry& a = doc->sprites().at(first.position);
        QStringList fields;
        if (sizes)
            fields << tr("%1 x %2").arg(a.width()).arg(a.height());
        if (axes)
            fields << tr("axis %1,%2").arg(a.header.axisX).arg(a.header.axisY);
        if (palettes)
            fields << tr("palette %1").arg(paletteId(a));
        if (auto* info = m_cards->findChild<QLabel*>(QStringLiteral("optimizeInfo0")))
            appendInfo(info, fields.join(QStringLiteral(", ")).toHtmlEscaped());
    }
}

void OptimizeComparePane::showPalettes(Project* project, const OptimizeItem& item)
{
    const QList<Place> all = places(item);
    SpriteFile* file = project->spriteFile(item.filePath, EditorId::Sprites);
    for (int i = 0; i < all.size(); ++i) {
        const Place& place = all.at(i);
        auto* grid = new PaletteWidget;
        grid->setObjectName(QStringLiteral("optimizePalette%1").arg(m_columns));
        grid->setFitWidth(true);
        const Card card = addCard(place, item.isGroup() ? i : -1, grid);
        if (!file || place.position < 0 || place.position >= file->document().palettes().size()) {
            appendInfo(card.info, tr("It can't be read.").toHtmlEscaped());
            continue;
        }
        grid->setColors(file->document().palettes().at(place.position)->palette.colors);
        if (item.isGroup())
            appendInfo(card.info, item.copies.at(i).note.toHtmlEscaped());
    }
}

void OptimizeComparePane::showSounds(Project* project, const OptimizeItem& item)
{
    const QList<Place> all = places(item);
    SoundFile* file = project->soundFile(item.filePath, EditorId::Sounds);
    const int count = file ? file->document().count() : 0;
    struct Heard
    {
        Formats::SampleBuffer buffer;
        int bits = 0;
        bool ok = false;
        std::shared_ptr<const Formats::Bytes> data;
    };
    QList<Heard> heard;
    for (const Place& place : all) {
        Heard h;
        if (place.position >= 0 && place.position < count) {
            h.data = file->document().sounds().at(place.position).data;
            if (auto decoded = SoundEdits::decode(file->document().sounds().at(place.position))) {
                h.buffer = std::move(decoded.value().buffer);
                h.bits = decoded.value().bitsPerSample;
                h.ok = true;
            }
        }
        heard << h;
    }
    const auto seconds = [](const Formats::SampleBuffer& b) {
        return b.sampleRate() ? double(b.frameCount()) / b.sampleRate() : 0.0;
    };
    for (int i = 0; i < all.size(); ++i) {
        const Place& place = all.at(i);
        auto* wave = new WaveformView;
        wave->setObjectName(QStringLiteral("optimizeWave%1").arg(m_columns));
        const Card card = addCard(place, item.isGroup() ? i : -1, wave);
        const Heard& h = heard.at(i);
        if (!h.ok) {
            appendInfo(card.info, tr("It can't be read.").toHtmlEscaped());
            continue;
        }
        wave->setBuffer(h.buffer);
        wave->zoomFit();
        QToolButton* play = addButton(card, QStringLiteral("snd_play"), tr("Play"), QStringLiteral("optimizePlay%1"));
        QToolButton* stop = addButton(card, QStringLiteral("snd_stop"), tr("Stop"), QStringLiteral("optimizeStop%1"));
        const auto buffer = std::make_shared<const Formats::SampleBuffer>(h.buffer);
        connect(play, &QToolButton::clicked, this, [this, wave, buffer] {
            if (!m_player) {
                m_player = new SoundPlayer(this);
                connect(m_player, &SoundPlayer::positionChanged, this, [this](qint64 frame) {
                    if (m_playing)
                        m_playing->setPlayPosition(frame);
                });
                connect(m_player, &SoundPlayer::finished, this, [this] {
                    if (m_playing)
                        m_playing->setPlayPosition(-1);
                });
            }
            if (m_playing)
                m_playing->setPlayPosition(-1);
            m_playing = wave;
            m_player->play(buffer);
        });
        connect(stop, &QToolButton::clicked, this, [this] {
            if (m_player)
                m_player->stop();
            if (m_playing)
                m_playing->setPlayPosition(-1);
        });
        if (i == 0 || !heard.first().ok || item.kind == Kind::SameSound)
            continue;
        const Heard& a = heard.first();
        QStringList fields;
        if (!(a.data == h.data || (a.data && h.data && *a.data == *h.data)))
            fields << bold(tr("other sound"), true);
        if (std::abs(seconds(a.buffer) - seconds(h.buffer)) > 0.005)
            fields << bold(tr("%1 seconds").arg(QLocale().toString(seconds(h.buffer), 'f', 2)), true);
        if (a.buffer.sampleRate() != h.buffer.sampleRate())
            fields << bold(tr("%1 Hz").arg(h.buffer.sampleRate()), true);
        if (a.bits != h.bits)
            fields << bold(tr("%1 bits").arg(h.bits), true);
        if (a.buffer.channels() != h.buffer.channels())
            fields << bold(h.buffer.channels() == 1 ? tr("mono") : tr("stereo"), true);
        appendInfo(card.info, fields.isEmpty() ? tr("Same").toHtmlEscaped() : fields.join(QStringLiteral(", ")));
    }
    if (item.kind == Kind::SameSound) {
        for (int i = 0; i < item.copies.size(); ++i) {
            if (auto* info = m_cards->findChild<QLabel*>(QStringLiteral("optimizeInfo%1").arg(i)))
                appendInfo(info, tr("Places in the code: %1").arg(item.copies.at(i).references.size()).toHtmlEscaped());
        }
    }
}

void OptimizeComparePane::showAnimations(Project* project, const OptimizeItem& item)
{
    SpriteFile* sprites = project->mainSpriteFile();
    const SpriteDocument* doc = sprites ? &sprites->document() : nullptr;
    QList<std::pair<Place, std::optional<AirAnimation>>> shown;
    if (item.kind == Kind::CommentedAnimation) {
        static const QRegularExpression commentMark(QStringLiteral("^\\s*;+"));
        QStringList lines =
            ProjectSearch::fileText({project}, item.filePath).split(QLatin1Char('\n')).mid(item.position, item.length);
        for (QString& line : lines)
            line.remove(commentMark);
        const AirDocument parsed = AirDocument::parse(lines);
        shown.append({places(item).first(),
                      parsed.count() > 0 ? std::optional<AirAnimation>(parsed.animations().first()) : std::nullopt});
    } else if (item.kind == Kind::RepeatedBoxes) {
        const AirDocument parsed =
            AirDocument::parse(ProjectSearch::fileText({project}, item.filePath).split(QLatin1Char('\n')));
        int animation = -1;
        int frame = -1;
        const bool found = parsed.locate(item.position, &animation, &frame) && animation >= 0;
        shown.append({places(item).first(),
                      found ? std::optional<AirAnimation>(parsed.animations().at(animation)) : std::nullopt});
    } else {
        for (const Place& place : places(item))
            shown.append({place, animationAt(project, place.path, place.position)});
    }
    const QStringList firstLines =
        item.kind == Kind::Animation && item.isGroup()
            ? blockAt(project, shown.first().first.path, shown.first().first.position, 0, Kind::Animation)
            : QStringList();
    for (int i = 0; i < shown.size(); ++i) {
        const auto& [place, animation] = shown.at(i);
        auto* player = new AnimationPlayer;
        player->setObjectName(QStringLiteral("optimizePlayer%1").arg(m_columns));
        if (m_context)
            player->applySettings(m_context->config());
        const Card card = addCard(place, item.isGroup() ? i : -1, player);
        if (!animation) {
            appendInfo(card.info, tr("It can't be read.").toHtmlEscaped());
            continue;
        }
        if (animation->frames.isEmpty()) {
            appendInfo(card.info, tr("It has no frames.").toHtmlEscaped());
            continue;
        }
        player->setAnimation(*animation, doc);
        m_players << player;
        QToolButton* play =
            addButton(card, QStringLiteral("anim_play"), tr("Play or pause"), QStringLiteral("optimizePlay%1"));
        QToolButton* stop = addButton(card, QStringLiteral("anim_stop"), tr("Stop"), QStringLiteral("optimizeStop%1"));
        connect(play, &QToolButton::clicked, player, [player] { player->setPlaying(!player->isPlaying()); });
        connect(stop, &QToolButton::clicked, player, &AnimationPlayer::stop);
        QStringList missing;
        for (int f = 0; f < animation->frames.size(); ++f) {
            const AirFrame& frame = animation->frames.at(f);
            const QString id = QStringLiteral("%1,%2").arg(frame.group).arg(frame.number);
            if (frame.group >= 0 && !player->hasSprite(f) && !missing.contains(id))
                missing << id;
        }
        if (!missing.isEmpty())
            appendInfo(card.info, bold(tr("Missing sprites: %1").arg(missing.join(QStringLiteral(", "))), true));
        if (item.kind == Kind::Animation && item.isGroup() && i > 0) {
            const int differ =
                diffLines(AirEdits::comparable(firstLines),
                          AirEdits::comparable(blockAt(project, place.path, place.position, 0, Kind::Animation)),
                          QLatin1Char(';'))
                    .changes;
            appendInfo(card.info,
                       differ == 0 ? tr("Same").toHtmlEscaped() : bold(tr("Lines that differ: %1").arg(differ), true));
        } else if (item.kind == Kind::SameFrames) {
            appendInfo(card.info,
                       tr("Places in the code: %1").arg(item.copies.at(i).references.size()).toHtmlEscaped());
        }
    }
}

void OptimizeComparePane::showCode(Project* project, const OptimizeItem& item)
{
    const QList<Place> all = places(item);
    const QChar comment = commentFor(item.filePath);
    QList<QStringList> texts;
    for (const Place& place : all)
        texts << blockAt(project, place.path, place.position, place.length, item.kind);
    QColor color = palette().color(QPalette::Highlight);
    color.setAlpha(MarkAlpha);
    for (int i = 0; i < all.size(); ++i) {
        QPlainTextEdit* edit = codeView(texts.at(i));
        edit->setObjectName(QStringLiteral("optimizeText%1").arg(m_columns));
        const Card card = addCard(all.at(i), item.isGroup() ? i : -1, edit);
        if (i == 0 || !item.isGroup())
            continue;
        const bool air = isAnimation(item.kind);
        const LineDiff diff =
            air ? diffLines(AirEdits::comparable(texts.first()), AirEdits::comparable(texts.at(i)), comment)
                : diffLines(texts.first(), texts.at(i), comment);
        QList<std::pair<int, QColor>> lines;
        for (int l = 0; l < diff.rightChanged.size(); ++l) {
            if (diff.rightChanged.at(l))
                lines.append({l, color});
        }
        mark(edit, lines);
        appendInfo(card.info, diff.changes == 0 ? tr("Same").toHtmlEscaped()
                                                : bold(tr("Lines that differ: %1").arg(diff.changes), true));
    }
}

void OptimizeComparePane::showEdit(Project* project, const OptimizeItem& item)
{
    const QStringList lines = ProjectSearch::fileText({project}, item.filePath).split(QLatin1Char('\n'));
    QSet<int> gone(item.lines.cbegin(), item.lines.cend());
    if (item.kind == Kind::CommentedCode) {
        for (int line = item.position; line < item.position + item.length; ++line)
            gone.insert(line);
    }
    const int first = item.position;
    const int last = item.position + std::max(item.length, 1) - 1;
    const int start = std::max(0, first - Context);
    const int end = std::min(int(lines.size()) - 1, last + Context);
    const QColor goes(220, 60, 60, MarkAlpha);
    QColor changes = palette().color(QPalette::Highlight);
    changes.setAlpha(MarkAlpha);
    QList<std::pair<int, QColor>> before;
    for (int line = start; line <= end; ++line) {
        if (gone.contains(line))
            before.append({line - start, goes});
    }
    for (const auto& [line, text] : item.rewrites)
        before.append({line - start, changes});
    QStringList result = lines;
    for (const auto& [line, text] : item.rewrites) {
        if (line >= 0 && line < result.size())
            result[line] = text;
    }
    QList<int> removed(gone.cbegin(), gone.cend());
    std::sort(removed.begin(), removed.end(), std::greater<int>());
    for (int line : std::as_const(removed)) {
        if (line >= 0 && line < result.size())
            result.removeAt(line);
    }
    int goneInView = 0;
    for (int line = start; line <= end; ++line)
        goneInView += gone.contains(line) ? 1 : 0;
    QList<std::pair<int, QColor>> after;
    for (const auto& [line, text] : item.rewrites) {
        int shift = 0;
        for (int r : std::as_const(removed))
            shift += r < line ? 1 : 0;
        after.append({line - shift - start, changes});
    }
    m_check->setText(tr("Reason: %1").arg(item.note) + QLatin1Char('\n') + tr("The marked lines go or change."));
    const QString file = QFileInfo(item.filePath).fileName();
    QPlainTextEdit* now = codeView(lines.mid(start, end - start + 1));
    now->setObjectName(QStringLiteral("optimizeText%1").arg(m_columns));
    addCard(Place{item.filePath, start, 0, tr("Now: %1, line %2").arg(file, QString::number(start + 1)), {}}, -1, now);
    mark(now, before);
    QPlainTextEdit* then = codeView(result.mid(start, end - start + 1 - goneInView));
    then->setObjectName(QStringLiteral("optimizeText%1").arg(m_columns));
    addCard(Place{item.filePath, start, 0, tr("After"), {}}, -1, then);
    mark(then, after);
}

void OptimizeComparePane::showFile(const OptimizeItem& item)
{
    const QFileInfo info(item.filePath);
    const Card card = addCard(places(item).first(), -1, nullptr);
    appendInfo(card.info, tr("%1 KB, changed %2")
                              .arg((info.size() + 1023) / 1024)
                              .arg(QLocale().toString(info.lastModified(), QLocale::ShortFormat))
                              .toHtmlEscaped());
    auto* folder = new QPushButton(tr("Show in folder"));
    folder->setObjectName(QStringLiteral("optimizeShowFolder"));
    const QString path = info.absolutePath();
    connect(folder, &QPushButton::clicked, this, [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); });
    card.buttons->insertWidget(0, folder);
    folder->show();
}

void OptimizeComparePane::showTakes(Project* project, const OptimizeItem& item)
{
    if (item.kind != Kind::Sprite || !item.isGroup() || item.stays == 0 || !item.goes(0))
        return;
    SpriteFile* file = project->spriteFile(item.filePath, EditorId::Sprites);
    const int count = file ? file->document().spriteCount() : 0;
    const OptimizeCopy& shown = item.copies.at(0);
    const OptimizeCopy& staying = item.copies.at(item.stays);
    if (shown.position >= count || staying.position >= count)
        return;
    const SpriteDocument& doc = file->document();
    const SpriteEntry& a = doc.sprites().at(shown.position);
    const SpriteEntry& b = doc.sprites().at(staying.position);
    const QSignalBlocker blockAxis(m_takeAxis);
    const QSignalBlocker blockPalette(m_takePalette);
    if (a.header.axisX != b.header.axisX || a.header.axisY != b.header.axisY) {
        m_takeAxis->setText(tr("Take the axis %1,%2 of the one shown now").arg(a.header.axisX).arg(a.header.axisY));
        m_takeAxis->setChecked(item.takeAxis);
        m_takeAxis->show();
    }
    if (doc.version() != Formats::SffVersion::V1 && paletteId(a) != paletteId(b)) {
        m_takePalette->setText(tr("Take the palette %1 of the one shown now").arg(paletteId(a)));
        m_takePalette->setChecked(item.takePalette);
        m_takePalette->show();
    }
}

void OptimizeComparePane::chooseStays(int copy)
{
    if (!m_item || copy == m_item->stays)
        return;
    m_item->stays = copy;
    Q_EMIT staysChanged(copy, m_item->takeAxis, m_item->takePalette);
    // The titles say which copies go.
    const OptimizeItem item = *m_item;
    showItem(m_project, &item);
}

void OptimizeComparePane::takesEdited()
{
    if (!m_item)
        return;
    m_item->takeAxis = m_takeAxis->isChecked();
    m_item->takePalette = m_takePalette->isChecked();
    Q_EMIT staysChanged(m_item->stays, m_item->takeAxis, m_item->takePalette);
}

} // namespace OFS
