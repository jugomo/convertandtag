#pragma once

#include "Mp3Converter.h"
#include "OutputPlanner.h"

#include <QHash>
#include <QMainWindow>
#include <QSet>
#include <QThreadPool>

#include <atomic>
#include <memory>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    void addPaths(const QStringList &paths);

#ifdef CAT_DEMO
    // Fills the window with fake songs and conversion progress, for README screenshots.
    // Never touches the disk or the saved preferences.
    void showDemo();
#endif

protected:
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    void closeEvent(QCloseEvent *e) override;

private:
    enum class State { Pending, Running, Done, Warning, Error, Skipped, Cancelled };

    void buildMenu();
    void showAbout();
    QWidget *buildFileList();
    QWidget *buildSettings();
    void addFile(const QString &path, const QString &baseDir);
    void addFolder(const QString &dir);
    void removeSelected();
    void clearList();

    void updateFormVisibility();
    void updateBitrateHint();
    void updateCounts();
    void setRunning(bool running);

    cat::ConvertOptions currentOptions() const;
    cat::OutputSettings currentOutput() const;

    void start();
    void cancel();
    void onProgress(quint64 id, int percent);
    void onFinished(quint64 id, const QString &output, const cat::ConvertResult &result);
    void onProbed(quint64 id, const cat::AudioInfo &info);
    void finishBatch();

    void setItemState(QTreeWidgetItem *item, State state, const QString &text, const QString &tooltip = {});
    QTreeWidgetItem *itemById(quint64 id) const { return m_items.value(id); }

    void loadSettings();
    void saveSettings() const;

    // Lista
    QTreeWidget *m_tree = nullptr;
    QPushButton *m_addFilesBtn = nullptr;
    QPushButton *m_addFolderBtn = nullptr;
    QPushButton *m_removeBtn = nullptr;
    QPushButton *m_clearBtn = nullptr;
    QLabel *m_countLabel = nullptr;

    // Formato
    QWidget *m_settingsPanel = nullptr;
    QFormLayout *m_formatForm = nullptr;
    QComboBox *m_rateCombo = nullptr;
    QComboBox *m_modeCombo = nullptr;
    QComboBox *m_bitrateCombo = nullptr;
    QComboBox *m_vbrCombo = nullptr;
    QComboBox *m_channelsCombo = nullptr;
    QComboBox *m_qualityCombo = nullptr;
    QLabel *m_bitrateHint = nullptr;

    // Etiquetas
    QCheckBox *m_copyTags = nullptr;
    QCheckBox *m_copyCover = nullptr;

    // Salida
    QFormLayout *m_outputForm = nullptr;
    QComboBox *m_destCombo = nullptr;
    QWidget *m_folderRow = nullptr;
    QLineEdit *m_folderEdit = nullptr;
    QCheckBox *m_keepStructure = nullptr;
    QLineEdit *m_suffixEdit = nullptr;
    QComboBox *m_existsCombo = nullptr;
    QSpinBox *m_threadsSpin = nullptr;

    // Barra inferior
    QProgressBar *m_totalProgress = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_openOutputBtn = nullptr;
    QPushButton *m_startBtn = nullptr;
    QPushButton *m_cancelBtn = nullptr;

    // Estado
    QThreadPool m_probePool;
    QThreadPool m_convertPool;
    std::shared_ptr<std::atomic_bool> m_cancel;
    QHash<quint64, QTreeWidgetItem *> m_items;
    QSet<QString> m_paths;
    quint64 m_nextId = 1;
    bool m_running = false;
    bool m_demo = false;
    int m_jobsTotal = 0;
    int m_jobsDone = 0;
    int m_jobsFailed = 0;
    int m_jobsWarned = 0;
    int m_jobsCancelled = 0;
    QString m_lastOutputDir;
};
