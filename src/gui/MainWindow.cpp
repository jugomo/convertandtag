#include "MainWindow.h"
#include "ProgressDelegate.h"

#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

using namespace cat;

namespace {

enum Column { ColFile, ColFolder, ColSource, ColTags, ColStatus, ColCount };

constexpr int IdRole = Qt::UserRole + 1;
constexpr int PathRole = Qt::UserRole + 2;
constexpr int BaseRole = Qt::UserRole + 3;
constexpr int OutputRole = Qt::UserRole + 4;

const int kSampleRates[] = {48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000};
const int kBitrates[] = {320, 256, 224, 192, 160, 128, 112, 96, 80, 64, 56, 48, 40, 32, 24, 16, 8};
const int kVbrApprox[] = {245, 225, 190, 175, 165, 130, 115, 100, 85, 65};

QString formatRate(int hz)
{
    // 44100 -> "44,1 kHz", 22050 -> "22,05 kHz", 48000 -> "48 kHz"
    return QStringLiteral("%1 kHz").arg(QLocale().toString(hz / 1000.0, 'g', 6));
}

QString formatDuration(int ms)
{
    const int s = ms / 1000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

bool isMp3(const QString &path)
{
    return path.endsWith(QLatin1String(".mp3"), Qt::CaseInsensitive);
}

} // namespace

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("ConvertAndTag"));
    setAcceptDrops(true);
    m_probePool.setMaxThreadCount(2);
    m_convertPool.setStackSize(kWorkerStackSize);

    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);

    auto *splitter = new QSplitter(Qt::Horizontal, central);
    splitter->addWidget(buildFileList());
    splitter->addWidget(buildSettings());
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 0);
    splitter->setCollapsible(1, false);
    root->addWidget(splitter, 1);

    // Barra inferior
    auto *bottom = new QHBoxLayout;
    m_totalProgress = new QProgressBar(central);
    m_totalProgress->setRange(0, 1);
    m_totalProgress->setValue(0);
    m_totalProgress->setTextVisible(false);
    m_statusLabel = new QLabel(QStringLiteral("Drop MP3 files or folders here"), central);
    m_openOutputBtn = new QPushButton(QStringLiteral("Open output folder"), central);
    m_openOutputBtn->setVisible(false);
    m_cancelBtn = new QPushButton(QStringLiteral("Cancel"), central);
    m_cancelBtn->setEnabled(false);
    m_startBtn = new QPushButton(QStringLiteral("Convert"), central);
    m_startBtn->setDefault(true);
    bottom->addWidget(m_statusLabel, 1);
    bottom->addWidget(m_totalProgress, 1);
    bottom->addWidget(m_openOutputBtn);
    bottom->addWidget(m_cancelBtn);
    bottom->addWidget(m_startBtn);
    root->addLayout(bottom);

    setCentralWidget(central);
    buildMenu();

    connect(m_startBtn, &QPushButton::clicked, this, &MainWindow::start);
    connect(m_cancelBtn, &QPushButton::clicked, this, &MainWindow::cancel);
    connect(m_openOutputBtn, &QPushButton::clicked, this, [this] {
        if (!m_lastOutputDir.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_lastOutputDir));
    });

    loadSettings();
    updateFormVisibility();
    updateBitrateHint();
    updateCounts();
    resize(1180, 640);
}

MainWindow::~MainWindow()
{
    if (m_cancel) m_cancel->store(true);
    m_convertPool.clear();
    m_convertPool.waitForDone();
    m_probePool.clear();
    m_probePool.waitForDone();
}

// ---------------------------------------------------------------------------
// Construcción de la interfaz

void MainWindow::buildMenu()
{
    QMenu *help = menuBar()->addMenu(QStringLiteral("Help"));
    QAction *about = help->addAction(QStringLiteral("About ConvertAndTag"));
    about->setMenuRole(QAction::AboutRole); // macOS: va al menú de la aplicación
    connect(about, &QAction::triggered, this, &MainWindow::showAbout);
}

void MainWindow::showAbout()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("About ConvertAndTag"));

    auto *layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(40, 28, 40, 20);
    layout->setSpacing(6);

    auto *icon = new QLabel(&dlg);
    const qreal dpr = devicePixelRatioF();
    QPixmap pm = QIcon(QStringLiteral(":/icon-256.png")).pixmap(QSize(112, 112), dpr);
    icon->setPixmap(pm);
    icon->setAlignment(Qt::AlignCenter);

    auto *name = new QLabel(QStringLiteral("ConvertAndTag"), &dlg);
    QFont nameFont = name->font();
    nameFont.setPointSizeF(nameFont.pointSizeF() * 1.6);
    nameFont.setBold(true);
    name->setFont(nameFont);

    auto *version = new QLabel(QStringLiteral("Version %1").arg(QCoreApplication::applicationVersion()), &dlg);
    auto *copyright = new QLabel(QStringLiteral("© jugomo - 2026"), &dlg);

    for (QLabel *l : {name, version, copyright}) {
        l->setAlignment(Qt::AlignCenter);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    layout->addWidget(icon);
    layout->addSpacing(8);
    layout->addWidget(name);
    layout->addWidget(version);
    layout->addWidget(copyright);
    layout->addSpacing(14);
    layout->addWidget(buttons, 0, Qt::AlignCenter);

    dlg.setFixedSize(std::max(dlg.sizeHint().width(), 320), dlg.sizeHint().height());
    dlg.exec();
}

QWidget *MainWindow::buildFileList()
{
    auto *panel = new QWidget(this);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *buttons = new QHBoxLayout;
    m_addFilesBtn = new QPushButton(QStringLiteral("Add files…"), panel);
    m_addFolderBtn = new QPushButton(QStringLiteral("Add folder…"), panel);
    m_removeBtn = new QPushButton(QStringLiteral("Remove"), panel);
    m_clearBtn = new QPushButton(QStringLiteral("Clear list"), panel);
    m_countLabel = new QLabel(panel);
    buttons->addWidget(m_addFilesBtn);
    buttons->addWidget(m_addFolderBtn);
    buttons->addWidget(m_removeBtn);
    buttons->addWidget(m_clearBtn);
    buttons->addStretch(1);
    buttons->addWidget(m_countLabel);
    layout->addLayout(buttons);

    m_tree = new QTreeWidget(panel);
    m_tree->setColumnCount(ColCount);
    m_tree->setHeaderLabels({QStringLiteral("File"), QStringLiteral("Folder"),
                             QStringLiteral("Original"), QStringLiteral("Tags"),
                             QStringLiteral("Status")});
    m_tree->setRootIsDecorated(false);
    m_tree->setUniformRowHeights(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setSortingEnabled(true);
    m_tree->sortByColumn(ColFile, Qt::AscendingOrder);
    m_tree->setItemDelegateForColumn(ColStatus, new ProgressDelegate(m_tree));
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(ColFile, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(ColFolder, QHeaderView::Interactive);
    m_tree->header()->resizeSection(ColFolder, 160);
    m_tree->header()->resizeSection(ColSource, 220);
    m_tree->header()->resizeSection(ColTags, 130);
    m_tree->header()->resizeSection(ColStatus, 170);
    layout->addWidget(m_tree, 1);

    auto *del = new QAction(m_tree);
    del->setShortcuts({QKeySequence::Delete, QKeySequence(Qt::Key_Backspace)});
    del->setShortcutContext(Qt::WidgetShortcut);
    m_tree->addAction(del);
    connect(del, &QAction::triggered, this, &MainWindow::removeSelected);

    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [](QTreeWidgetItem *item) {
        const QString out = item->data(ColFile, OutputRole).toString();
        const QString path = out.isEmpty() ? item->data(ColFile, PathRole).toString() : out;
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    });

    connect(m_addFilesBtn, &QPushButton::clicked, this, [this] {
        QSettings s;
        const QStringList files = QFileDialog::getOpenFileNames(
            this, QStringLiteral("Add MP3 files"), s.value(QStringLiteral("lastInputDir")).toString(),
            QStringLiteral("MP3 (*.mp3 *.MP3)"));
        if (files.isEmpty()) return;
        s.setValue(QStringLiteral("lastInputDir"), QFileInfo(files.first()).absolutePath());
        addPaths(files);
    });
    connect(m_addFolderBtn, &QPushButton::clicked, this, [this] {
        QSettings s;
        const QString dir = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Add folder (including subfolders)"),
            s.value(QStringLiteral("lastInputDir")).toString());
        if (dir.isEmpty()) return;
        s.setValue(QStringLiteral("lastInputDir"), dir);
        addPaths({dir});
    });
    connect(m_removeBtn, &QPushButton::clicked, this, &MainWindow::removeSelected);
    connect(m_clearBtn, &QPushButton::clicked, this, &MainWindow::clearList);

    return panel;
}

QWidget *MainWindow::buildSettings()
{
    m_settingsPanel = new QWidget(this);
    m_settingsPanel->setMinimumWidth(340);
    auto *layout = new QVBoxLayout(m_settingsPanel);
    layout->setContentsMargins(0, 0, 0, 0);

    // --- Formato ---
    auto *formatBox = new QGroupBox(QStringLiteral("Output format"), m_settingsPanel);
    m_formatForm = new QFormLayout(formatBox);

    m_rateCombo = new QComboBox(formatBox);
    m_rateCombo->addItem(QStringLiteral("Same as original"), 0);
    for (int r : kSampleRates)
        m_rateCombo->addItem(QStringLiteral("%1 Hz").arg(QLocale().toString(r)), r);
    m_formatForm->addRow(QStringLiteral("Sample rate:"), m_rateCombo);

    m_modeCombo = new QComboBox(formatBox);
    m_modeCombo->addItem(QStringLiteral("CBR – constant bitrate"), int(BitrateMode::CBR));
    m_modeCombo->addItem(QStringLiteral("VBR – variable bitrate"), int(BitrateMode::VBR));
    m_modeCombo->addItem(QStringLiteral("ABR – average bitrate"), int(BitrateMode::ABR));
    m_formatForm->addRow(QStringLiteral("Mode:"), m_modeCombo);

    m_bitrateCombo = new QComboBox(formatBox);
    for (int b : kBitrates)
        m_bitrateCombo->addItem(QStringLiteral("%1 kbps").arg(b), b);
    m_formatForm->addRow(QStringLiteral("Bitrate:"), m_bitrateCombo);

    m_vbrCombo = new QComboBox(formatBox);
    for (int q = 0; q <= 9; ++q)
        m_vbrCombo->addItem(QStringLiteral("V%1  (≈ %2 kbps)%3")
                                .arg(q).arg(kVbrApprox[q])
                                .arg(q == 0 ? QStringLiteral("  best") : q == 9 ? QStringLiteral("  smallest") : QString()),
                            q);
    m_formatForm->addRow(QStringLiteral("VBR quality:"), m_vbrCombo);

    m_bitrateHint = new QLabel(formatBox);
    m_bitrateHint->setWordWrap(true);
    m_bitrateHint->setStyleSheet(QStringLiteral("color: #b26a00;"));
    m_formatForm->addRow(m_bitrateHint);

    m_channelsCombo = new QComboBox(formatBox);
    m_channelsCombo->addItem(QStringLiteral("Same as original"), int(ChannelMode::Keep));
    m_channelsCombo->addItem(QStringLiteral("Mono"), int(ChannelMode::Mono));
    m_formatForm->addRow(QStringLiteral("Channels:"), m_channelsCombo);

    m_qualityCombo = new QComboBox(formatBox);
    m_qualityCombo->addItem(QStringLiteral("Maximum (slowest)"), 0);
    m_qualityCombo->addItem(QStringLiteral("High (recommended)"), 2);
    m_qualityCombo->addItem(QStringLiteral("Normal"), 5);
    m_qualityCombo->addItem(QStringLiteral("Fast"), 7);
    m_formatForm->addRow(QStringLiteral("Encoder:"), m_qualityCombo);
    layout->addWidget(formatBox);

    // --- Etiquetas ---
    auto *tagsBox = new QGroupBox(QStringLiteral("Tags"), m_settingsPanel);
    auto *tagsLayout = new QVBoxLayout(tagsBox);
    m_copyTags = new QCheckBox(QStringLiteral("Copy ID3 tags (title, artist, album…)"), tagsBox);
    m_copyCover = new QCheckBox(QStringLiteral("Copy cover art"), tagsBox);
    m_copyTags->setChecked(true);
    m_copyCover->setChecked(true);
    tagsLayout->addWidget(m_copyTags);
    tagsLayout->addWidget(m_copyCover);
    layout->addWidget(tagsBox);

    // --- Salida ---
    auto *outBox = new QGroupBox(QStringLiteral("Destination"), m_settingsPanel);
    m_outputForm = new QFormLayout(outBox);

    m_destCombo = new QComboBox(outBox);
    m_destCombo->addItem(QStringLiteral("In another folder"), int(Destination::Folder));
    m_destCombo->addItem(QStringLiteral("Next to the original, with a suffix"), int(Destination::SameFolderWithSuffix));
    m_destCombo->addItem(QStringLiteral("Replace the originals"), int(Destination::ReplaceOriginal));
    m_outputForm->addRow(QStringLiteral("Save:"), m_destCombo);

    m_folderRow = new QWidget(outBox);
    auto *folderLayout = new QHBoxLayout(m_folderRow);
    folderLayout->setContentsMargins(0, 0, 0, 0);
    m_folderEdit = new QLineEdit(m_folderRow);
    m_folderEdit->setPlaceholderText(QStringLiteral("Choose a folder"));
    auto *browse = new QPushButton(QStringLiteral("…"), m_folderRow);
    browse->setFixedWidth(32);
    folderLayout->addWidget(m_folderEdit, 1);
    folderLayout->addWidget(browse);
    m_outputForm->addRow(QStringLiteral("Folder:"), m_folderRow);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Output folder"), m_folderEdit->text());
        if (!dir.isEmpty()) m_folderEdit->setText(QDir::toNativeSeparators(dir));
    });

    m_keepStructure = new QCheckBox(QStringLiteral("Keep subfolders"), outBox);
    m_keepStructure->setChecked(true);
    m_keepStructure->setToolTip(QStringLiteral("When adding a folder, mirror its subfolder structure in the destination."));
    m_outputForm->addRow(QString(), m_keepStructure);

    m_suffixEdit = new QLineEdit(QStringLiteral("_conv"), outBox);
    m_outputForm->addRow(QStringLiteral("Suffix:"), m_suffixEdit);

    m_existsCombo = new QComboBox(outBox);
    m_existsCombo->addItem(QStringLiteral("Rename (add number)"), int(ExistsPolicy::Rename));
    m_existsCombo->addItem(QStringLiteral("Overwrite"), int(ExistsPolicy::Overwrite));
    m_existsCombo->addItem(QStringLiteral("Skip"), int(ExistsPolicy::Skip));
    m_outputForm->addRow(QStringLiteral("If it exists:"), m_existsCombo);

    m_threadsSpin = new QSpinBox(outBox);
    m_threadsSpin->setRange(1, std::max(1, QThread::idealThreadCount() * 2));
    m_threadsSpin->setValue(std::max(1, QThread::idealThreadCount()));
    m_outputForm->addRow(QStringLiteral("Simultaneous:"), m_threadsSpin);
    layout->addWidget(outBox);

    layout->addStretch(1);

    auto refresh = [this] { updateFormVisibility(); updateBitrateHint(); };
    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, refresh);
    connect(m_rateCombo, &QComboBox::currentIndexChanged, this, refresh);
    connect(m_bitrateCombo, &QComboBox::currentIndexChanged, this, refresh);
    connect(m_destCombo, &QComboBox::currentIndexChanged, this, refresh);

    return m_settingsPanel;
}

void MainWindow::updateFormVisibility()
{
    const auto mode = BitrateMode(m_modeCombo->currentData().toInt());
    m_formatForm->setRowVisible(m_bitrateCombo, mode != BitrateMode::VBR);
    m_formatForm->setRowVisible(m_vbrCombo, mode == BitrateMode::VBR);

    const auto dest = Destination(m_destCombo->currentData().toInt());
    m_outputForm->setRowVisible(m_folderRow, dest == Destination::Folder);
    m_outputForm->setRowVisible(m_keepStructure, dest == Destination::Folder);
    m_outputForm->setRowVisible(m_suffixEdit, dest == Destination::SameFolderWithSuffix);
    m_outputForm->setRowVisible(m_existsCombo, dest != Destination::ReplaceOriginal);
}

void MainWindow::updateBitrateHint()
{
    const int rate = m_rateCombo->currentData().toInt();
    const auto mode = BitrateMode(m_modeCombo->currentData().toInt());
    QString hint;
    if (rate > 0 && mode != BitrateMode::VBR) {
        int minK, maxK;
        validBitrateRange(rate, &minK, &maxK);
        const int br = m_bitrateCombo->currentData().toInt();
        if (br > maxK || br < minK)
            hint = QStringLiteral("At %1 Hz, MP3 supports %2 to %3 kbps; %4 kbps will be used.")
                       .arg(QLocale().toString(rate)).arg(minK).arg(maxK).arg(std::clamp(br, minK, maxK));
    }
    m_bitrateHint->setText(hint);
    m_formatForm->setRowVisible(m_bitrateHint, !hint.isEmpty());
}

// ---------------------------------------------------------------------------
// Lista de ficheros

void MainWindow::addPaths(const QStringList &paths)
{
    if (m_running) return;
    m_tree->setSortingEnabled(false);
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir())
            addFolder(fi.absoluteFilePath());
        else if (fi.isFile() && isMp3(p))
            addFile(fi.absoluteFilePath(), fi.absolutePath());
    }
    m_tree->setSortingEnabled(true);
    updateCounts();
}

void MainWindow::addFolder(const QString &dir)
{
    QDirIterator it(dir, {QStringLiteral("*.mp3"), QStringLiteral("*.MP3")}, QDir::Files,
                    QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
    while (it.hasNext())
        addFile(it.next(), dir);
}

void MainWindow::addFile(const QString &path, const QString &baseDir)
{
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (canonical.isEmpty() || m_paths.contains(canonical))
        return;
    m_paths.insert(canonical);

    const quint64 id = m_nextId++;
    const QFileInfo fi(path);
    auto *item = new QTreeWidgetItem(m_tree);
    item->setText(ColFile, fi.fileName());
    item->setToolTip(ColFile, QDir::toNativeSeparators(fi.absoluteFilePath()));
    item->setText(ColFolder, QDir::toNativeSeparators(fi.absolutePath()));
    item->setToolTip(ColFolder, QDir::toNativeSeparators(fi.absolutePath()));
    item->setText(ColSource, QStringLiteral("…"));
    item->setData(ColFile, IdRole, id);
    item->setData(ColFile, PathRole, fi.absoluteFilePath());
    item->setData(ColFile, BaseRole, baseDir);
    setItemState(item, State::Pending, QStringLiteral("Pending"));
    m_items.insert(id, item);

    m_probePool.start([this, id, path] {
        const AudioInfo info = probeFile(path);
        QMetaObject::invokeMethod(this, [this, id, info] { onProbed(id, info); }, Qt::QueuedConnection);
    });
}

void MainWindow::onProbed(quint64 id, const AudioInfo &info)
{
    QTreeWidgetItem *item = itemById(id);
    if (!item) return;

    if (!info.ok) {
        item->setText(ColSource, QStringLiteral("—"));
        setItemState(item, State::Error, info.error);
        return;
    }
    item->setText(ColSource, QStringLiteral("%1 · %2 kbps · %3 · %4")
                                 .arg(formatRate(info.sampleRate))
                                 .arg(info.bitrate)
                                 .arg(info.channels == 1 ? QStringLiteral("mono") : QStringLiteral("stereo"),
                                      formatDuration(info.lengthMs)));

    QStringList tags;
    if (info.id3v2Version) tags << QStringLiteral("ID3v2.%1").arg(info.id3v2Version);
    if (info.hasId3v1) tags << QStringLiteral("ID3v1");
    if (info.hasCover) tags << QStringLiteral("cover");
    item->setText(ColTags, tags.isEmpty() ? QStringLiteral("—") : tags.join(QStringLiteral(" · ")));
}

void MainWindow::removeSelected()
{
    if (m_running) return;
    const auto selected = m_tree->selectedItems();
    for (QTreeWidgetItem *item : selected) {
        m_items.remove(item->data(ColFile, IdRole).toULongLong());
        m_paths.remove(QFileInfo(item->data(ColFile, PathRole).toString()).canonicalFilePath());
        delete item;
    }
    updateCounts();
}

void MainWindow::clearList()
{
    if (m_running) return;
    m_tree->clear();
    m_items.clear();
    m_paths.clear();
    m_openOutputBtn->setVisible(false);
    m_totalProgress->setValue(0);
    updateCounts();
}

void MainWindow::updateCounts()
{
    const int n = m_tree->topLevelItemCount();
    m_countLabel->setText(n == 1 ? QStringLiteral("1 file") : QStringLiteral("%1 files").arg(n));
    m_startBtn->setEnabled(!m_running && n > 0);
    m_removeBtn->setEnabled(!m_running && n > 0);
    m_clearBtn->setEnabled(!m_running && n > 0);
}

void MainWindow::setItemState(QTreeWidgetItem *item, State state, const QString &text, const QString &tooltip)
{
    item->setText(ColStatus, text);
    item->setToolTip(ColStatus, tooltip.isEmpty() ? text : tooltip);
    item->setData(ColStatus, ProgressDelegate::ProgressRole, state == State::Running ? 0 : -1);

    QColor color;
    switch (state) {
    case State::Done: color = QColor(0x2e, 0x7d, 0x32); break;
    case State::Warning: color = QColor(0xb2, 0x6a, 0x00); break;
    case State::Error: color = QColor(0xc6, 0x28, 0x28); break;
    case State::Skipped:
    case State::Cancelled: color = m_tree->palette().color(QPalette::PlaceholderText); break;
    default: break;
    }
    item->setForeground(ColStatus, color.isValid() ? QBrush(color) : QBrush());
}

// ---------------------------------------------------------------------------
// Conversión

ConvertOptions MainWindow::currentOptions() const
{
    ConvertOptions o;
    o.sampleRate = m_rateCombo->currentData().toInt();
    o.mode = BitrateMode(m_modeCombo->currentData().toInt());
    o.bitrate = m_bitrateCombo->currentData().toInt();
    o.vbrQuality = m_vbrCombo->currentData().toInt();
    o.channels = ChannelMode(m_channelsCombo->currentData().toInt());
    o.encoderQuality = m_qualityCombo->currentData().toInt();
    o.copyTags = m_copyTags->isChecked();
    o.copyCover = m_copyCover->isChecked();
    return o;
}

OutputSettings MainWindow::currentOutput() const
{
    OutputSettings s;
    s.destination = Destination(m_destCombo->currentData().toInt());
    s.folder = QDir::fromNativeSeparators(m_folderEdit->text().trimmed());
    s.keepStructure = m_keepStructure->isChecked();
    s.suffix = m_suffixEdit->text();
    s.exists = ExistsPolicy(m_existsCombo->currentData().toInt());
    return s;
}

void MainWindow::start()
{
    if (m_running || m_tree->topLevelItemCount() == 0) return;

    const ConvertOptions opt = currentOptions();
    const OutputSettings out = currentOutput();

    if (out.destination == Destination::Folder) {
        if (out.folder.isEmpty()) {
            QMessageBox::warning(this, windowTitle(), QStringLiteral("Choose the output folder."));
            m_folderEdit->setFocus();
            return;
        }
        if (!QDir().mkpath(out.folder)) {
            QMessageBox::warning(this, windowTitle(), QStringLiteral("Cannot create the output folder."));
            return;
        }
    } else if (out.destination == Destination::SameFolderWithSuffix && out.suffix.trimmed().isEmpty()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Enter a suffix, or choose another destination."));
        return;
    } else if (out.destination == Destination::ReplaceOriginal) {
        const auto answer = QMessageBox::warning(
            this, windowTitle(),
            QStringLiteral("%1 original files will be replaced by their converted version.\n"
                           "This cannot be undone. Continue?").arg(m_tree->topLevelItemCount()),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes) return;
    }

    saveSettings();
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_convertPool.setMaxThreadCount(m_threadsSpin->value());
    m_jobsTotal = m_jobsDone = m_jobsFailed = m_jobsWarned = m_jobsCancelled = 0;
    m_lastOutputDir = out.destination == Destination::Folder ? out.folder : QString();
    m_openOutputBtn->setVisible(false);

    OutputPlanner planner(out);
    QList<QTreeWidgetItem *> queue;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        queue << m_tree->topLevelItem(i);

    setRunning(true);
    for (QTreeWidgetItem *item : queue) {
        const quint64 id = item->data(ColFile, IdRole).toULongLong();
        const QString input = item->data(ColFile, PathRole).toString();
        item->setData(ColFile, OutputRole, QVariant());

        if (!QFileInfo::exists(input)) {
            setItemState(item, State::Error, QStringLiteral("Not found"));
            continue;
        }
        QString reason;
        const QString output = planner.plan(input, item->data(ColFile, BaseRole).toString(), &reason);
        if (output.isEmpty()) {
            setItemState(item, State::Skipped, QStringLiteral("Skipped: %1").arg(reason));
            continue;
        }
        if (!QDir().mkpath(QFileInfo(output).absolutePath())) {
            setItemState(item, State::Error, QStringLiteral("Cannot create the folder"));
            continue;
        }

        setItemState(item, State::Pending, QStringLiteral("Queued"));
        ++m_jobsTotal;

        auto cancelFlag = m_cancel;
        m_convertPool.start([this, id, input, output, opt, cancelFlag] {
            if (cancelFlag->load()) {
                ConvertResult r;
                r.cancelled = true;
                QMetaObject::invokeMethod(this, [this, id, output, r] { onFinished(id, output, r); }, Qt::QueuedConnection);
                return;
            }
            QMetaObject::invokeMethod(this, [this, id] { onProgress(id, 0); }, Qt::QueuedConnection);
            int last = 0;
            const ConvertResult r = convertFile(input, output, opt, [this, id, &last](double f) {
                const int pct = int(f * 100);
                if (pct != last) {
                    last = pct;
                    QMetaObject::invokeMethod(this, [this, id, pct] { onProgress(id, pct); }, Qt::QueuedConnection);
                }
            }, cancelFlag.get());
            QMetaObject::invokeMethod(this, [this, id, output, r] { onFinished(id, output, r); }, Qt::QueuedConnection);
        });
    }

    m_totalProgress->setRange(0, std::max(1, m_jobsTotal));
    m_totalProgress->setValue(0);
    m_statusLabel->setText(QStringLiteral("Converting %1 files…").arg(m_jobsTotal));
    if (m_jobsTotal == 0)
        finishBatch();
}

void MainWindow::cancel()
{
    if (!m_running || !m_cancel) return;
    m_cancel->store(true);
    m_cancelBtn->setEnabled(false);
    m_statusLabel->setText(QStringLiteral("Cancelling…"));
}

void MainWindow::onProgress(quint64 id, int percent)
{
    QTreeWidgetItem *item = itemById(id);
    if (!item) return;
    item->setData(ColStatus, ProgressDelegate::ProgressRole, std::min(percent, 99));
}

void MainWindow::onFinished(quint64 id, const QString &output, const ConvertResult &r)
{
    ++m_jobsDone;
    if (QTreeWidgetItem *item = itemById(id)) {
        if (r.cancelled) {
            ++m_jobsCancelled;
            setItemState(item, State::Cancelled, QStringLiteral("Cancelled"));
        } else if (!r.ok) {
            ++m_jobsFailed;
            setItemState(item, State::Error, QStringLiteral("Error: %1").arg(r.error), r.error);
        } else {
            item->setData(ColFile, OutputRole, output);
            const QString tip = QDir::toNativeSeparators(output);
            if (r.warnings.isEmpty()) {
                setItemState(item, State::Done, QStringLiteral("✓ Done"), tip);
            } else {
                ++m_jobsWarned;
                setItemState(item, State::Warning, QStringLiteral("✓ With warnings"),
                             tip + QStringLiteral("\n\n") + r.warnings.join(QLatin1Char('\n')));
            }
        }
    }
    m_totalProgress->setValue(m_jobsDone);
    m_statusLabel->setText(QStringLiteral("%1 of %2").arg(m_jobsDone).arg(m_jobsTotal));
    if (m_jobsDone >= m_jobsTotal)
        finishBatch();
}

void MainWindow::finishBatch()
{
    const bool cancelled = m_cancel && m_cancel->load();
    setRunning(false);

    const int ok = m_jobsDone - m_jobsFailed - m_jobsCancelled;
    QString msg;
    if (cancelled)
        msg = QStringLiteral("Cancelled: %1 converted").arg(ok);
    else if (m_jobsTotal == 0)
        msg = QStringLiteral("Nothing to convert.");
    else
        msg = QStringLiteral("Finished: %1 converted").arg(ok);
    if (m_jobsFailed) msg += QStringLiteral(", %1 failed").arg(m_jobsFailed);
    if (m_jobsWarned) msg += QStringLiteral(", %1 with warnings (hover over the status)").arg(m_jobsWarned);
    m_statusLabel->setText(msg);
    m_openOutputBtn->setVisible(!m_lastOutputDir.isEmpty() && m_jobsTotal > 0);
}

void MainWindow::setRunning(bool running)
{
    m_running = running;
    m_settingsPanel->setEnabled(!running);
    m_addFilesBtn->setEnabled(!running);
    m_addFolderBtn->setEnabled(!running);
    m_cancelBtn->setEnabled(running);
    setAcceptDrops(!running);
    updateCounts();
}

// ---------------------------------------------------------------------------
// Eventos

void MainWindow::dragEnterEvent(QDragEnterEvent *e)
{
    if (!m_running && e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *e)
{
    QStringList paths;
    for (const QUrl &url : e->mimeData()->urls())
        if (url.isLocalFile()) paths << url.toLocalFile();
    addPaths(paths);
    e->acceptProposedAction();
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (m_running && !m_demo) {
        const auto answer = QMessageBox::question(
            this, windowTitle(), QStringLiteral("A conversion is in progress. Cancel it and quit?"));
        if (answer != QMessageBox::Yes) {
            e->ignore();
            return;
        }
        m_cancel->store(true);
        m_convertPool.clear();
        m_convertPool.waitForDone();
    }
    saveSettings();
    e->accept();
}

// ---------------------------------------------------------------------------
// Preferencias

static void selectData(QComboBox *combo, const QVariant &value)
{
    const int i = combo->findData(value);
    if (i >= 0) combo->setCurrentIndex(i);
}

void MainWindow::loadSettings()
{
    QSettings s;
    selectData(m_rateCombo, s.value(QStringLiteral("sampleRate"), 44100));
    selectData(m_modeCombo, s.value(QStringLiteral("mode"), int(BitrateMode::CBR)));
    selectData(m_bitrateCombo, s.value(QStringLiteral("bitrate"), 192));
    selectData(m_vbrCombo, s.value(QStringLiteral("vbrQuality"), 2));
    selectData(m_channelsCombo, s.value(QStringLiteral("channels"), int(ChannelMode::Keep)));
    selectData(m_qualityCombo, s.value(QStringLiteral("encoderQuality"), 2));
    m_copyTags->setChecked(s.value(QStringLiteral("copyTags"), true).toBool());
    m_copyCover->setChecked(s.value(QStringLiteral("copyCover"), true).toBool());
    selectData(m_destCombo, s.value(QStringLiteral("destination"), int(Destination::Folder)));
    m_folderEdit->setText(s.value(QStringLiteral("outputFolder"),
                                  QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::MusicLocation)
                                                           + QStringLiteral("/Converted"))).toString());
    m_keepStructure->setChecked(s.value(QStringLiteral("keepStructure"), true).toBool());
    m_suffixEdit->setText(s.value(QStringLiteral("suffix"), QStringLiteral("_conv")).toString());
    selectData(m_existsCombo, s.value(QStringLiteral("exists"), int(ExistsPolicy::Rename)));
    m_threadsSpin->setValue(s.value(QStringLiteral("threads"), QThread::idealThreadCount()).toInt());
    restoreGeometry(s.value(QStringLiteral("geometry")).toByteArray());
}

void MainWindow::saveSettings() const
{
    if (m_demo) return;
    QSettings s;
    s.setValue(QStringLiteral("sampleRate"), m_rateCombo->currentData());
    s.setValue(QStringLiteral("mode"), m_modeCombo->currentData());
    s.setValue(QStringLiteral("bitrate"), m_bitrateCombo->currentData());
    s.setValue(QStringLiteral("vbrQuality"), m_vbrCombo->currentData());
    s.setValue(QStringLiteral("channels"), m_channelsCombo->currentData());
    s.setValue(QStringLiteral("encoderQuality"), m_qualityCombo->currentData());
    s.setValue(QStringLiteral("copyTags"), m_copyTags->isChecked());
    s.setValue(QStringLiteral("copyCover"), m_copyCover->isChecked());
    s.setValue(QStringLiteral("destination"), m_destCombo->currentData());
    s.setValue(QStringLiteral("outputFolder"), m_folderEdit->text());
    s.setValue(QStringLiteral("keepStructure"), m_keepStructure->isChecked());
    s.setValue(QStringLiteral("suffix"), m_suffixEdit->text());
    s.setValue(QStringLiteral("exists"), m_existsCombo->currentData());
    s.setValue(QStringLiteral("threads"), m_threadsSpin->value());
    s.setValue(QStringLiteral("geometry"), saveGeometry());
}

#ifdef CAT_DEMO
// ---------------------------------------------------------------------------
// Demo (CAT_DEMO builds only)

void MainWindow::showDemo()
{
    m_demo = true;

    struct Song { const char *file; const char *folder; const char *source; const char *tags; int progress; };
    // progress: 100 = done, 1..99 = running, 0 = queued
    static const Song songs[] = {
        {"01 - Morning Light.mp3",     "Aurora Lane - Northbound",  "44.1 kHz · 320 kbps · stereo · 3:58", "ID3v2.4 · ID3v1 · cover", 100},
        {"02 - Paper Boats.mp3",       "Aurora Lane - Northbound",  "44.1 kHz · 320 kbps · stereo · 4:12", "ID3v2.4 · ID3v1 · cover", 100},
        {"03 - Northbound.mp3",        "Aurora Lane - Northbound",  "44.1 kHz · 320 kbps · stereo · 5:03", "ID3v2.4 · ID3v1 · cover", 100},
        {"04 - Glass Harbour.mp3",     "Aurora Lane - Northbound",  "44.1 kHz · 320 kbps · stereo · 3:41", "ID3v2.4 · ID3v1 · cover", 87},
        {"05 - Static Bloom.mp3",      "Aurora Lane - Northbound",  "44.1 kHz · 320 kbps · stereo · 4:27", "ID3v2.4 · ID3v1 · cover", 62},
        {"06 - Low Tide.mp3",          "Aurora Lane - Northbound",  "44.1 kHz · 320 kbps · stereo · 6:15", "ID3v2.4 · ID3v1 · cover", 34},
        {"07 - Lanterns.mp3",          "Aurora Lane - Northbound",  "44.1 kHz · 320 kbps · stereo · 3:22", "ID3v2.4 · ID3v1 · cover", 11},
        {"01 - Copper Sky.mp3",        "The Quiet Engines - Relay", "48 kHz · 256 kbps · stereo · 4:49",   "ID3v2.3 · cover",         0},
        {"02 - Relay.mp3",             "The Quiet Engines - Relay", "48 kHz · 256 kbps · stereo · 3:36",   "ID3v2.3 · cover",         0},
        {"03 - Signal Fire.mp3",       "The Quiet Engines - Relay", "48 kHz · 256 kbps · stereo · 5:10",   "ID3v2.3 · cover",         0},
        {"04 - Wires.mp3",             "The Quiet Engines - Relay", "48 kHz · 256 kbps · stereo · 2:58",   "ID3v2.3 · cover",         0},
        {"Interview - Episode 12.mp3", "Podcasts",                  "44.1 kHz · 128 kbps · mono · 42:07",  "ID3v2.3 · ID3v1",         0},
    };

    m_tree->setSortingEnabled(false);
    m_tree->clear();
    int done = 0;
    for (const Song &song : songs) {
        auto *item = new QTreeWidgetItem(m_tree);
        item->setText(ColFile, QString::fromUtf8(song.file));
        item->setText(ColFolder, QStringLiteral("~/Music/") + QString::fromUtf8(song.folder));
        item->setText(ColSource, QString::fromUtf8(song.source));
        item->setText(ColTags, QString::fromUtf8(song.tags));
        if (song.progress >= 100) {
            setItemState(item, State::Done, QStringLiteral("✓ Done"));
            ++done;
        } else if (song.progress > 0) {
            setItemState(item, State::Running, QString());
            item->setData(ColStatus, ProgressDelegate::ProgressRole, song.progress);
        } else {
            setItemState(item, State::Pending, QStringLiteral("Queued"));
        }
    }

    selectData(m_rateCombo, 44100);
    selectData(m_modeCombo, int(BitrateMode::CBR));
    selectData(m_bitrateCombo, 128);
    selectData(m_channelsCombo, int(ChannelMode::Keep));
    selectData(m_qualityCombo, 2);
    m_copyTags->setChecked(true);
    m_copyCover->setChecked(true);
    selectData(m_destCombo, int(Destination::Folder));
    m_folderEdit->setText(QStringLiteral("~/Music/Converted"));
    m_keepStructure->setChecked(true);
    selectData(m_existsCombo, int(ExistsPolicy::Rename));
    m_threadsSpin->setValue(4);
    updateFormVisibility();
    updateBitrateHint();

    m_tree->header()->resizeSection(ColFolder, 280);
    m_tree->header()->resizeSection(ColSource, 280);
    m_tree->header()->resizeSection(ColTags, 190);

    const int total = int(std::size(songs));
    setRunning(true);
    m_totalProgress->setRange(0, total);
    m_totalProgress->setValue(done);
    m_statusLabel->setText(QStringLiteral("%1 of %2").arg(done).arg(total));
}
#endif
