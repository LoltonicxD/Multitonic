#pragma once

#include "core/Tool.h"
#include "tools/document/DocConverter.h"

#include <QVector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace mt {

class DocumentTool : public Tool
{
public:
    QString id() const override { return QStringLiteral("document"); }
    QString name() const override;
    QString description() const override;
    QString iconName() const override { return QStringLiteral("utilities/file-text"); }
    QColor accentColor() const override { return QColor(0x60, 0xA5, 0xFA); }
    bool availableOnMobile() const override { return true; }
    ToolPage *createPage(QWidget *parent) override;
};

// Conversion de documents (Word, OpenDocument…) en PDF, par lots.
class DocumentPage : public ToolPage
{
    Q_OBJECT
public:
    explicit DocumentPage(QWidget *parent = nullptr);
    void openFiles(const QStringList &files) override;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    struct Job
    {
        enum State { Waiting, Running, Done, Failed, Canceled };
        QString input;
        QString output;
        State state = Waiting;
        QString message;
        QStringList warnings;
        docs::Engine engine = docs::Engine::Auto;
    };

    QWidget *buildQueue();
    QWidget *buildSettings();
    void addFiles(const QStringList &paths);
    void updateRow(int row);
    void updateSummary();
    void refreshEngines();
    void start();
    void runNext();
    QString outputDir() const;

    QVector<Job> m_jobs;
    docs::Converter *m_converter;
    int m_current = -1;
    bool m_running = false;

    QTableWidget *m_table;
    QWidget *m_emptyHint;
    QLabel *m_summary;
    QPushButton *m_startButton;
    QPushButton *m_stopButton;

    QComboBox *m_engine;
    QLabel *m_engineInfo;
    QLabel *m_loStatus;
    QLabel *m_wordStatus;
    QCheckBox *m_sameFolder;
    QLineEdit *m_outputDir;
    QCheckBox *m_openAfter;
};

} // namespace mt
