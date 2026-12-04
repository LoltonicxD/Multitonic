#pragma once

#include "core/Tool.h"
#include "tools/schema/Library.h"

class QAction;
class QLabel;
class QPushButton;
class QTimer;

namespace mt::schema {

class Inspector;
class LibraryPanel;
class Scene;
class View;

// Page de l'outil « Plan de feu et régie » : bibliothèque, canevas, inspecteur.
class SchemaPage : public ToolPage
{
    Q_OBJECT
public:
    explicit SchemaPage(QWidget *parent = nullptr);

    void openFiles(const QStringList &files) override;

    Scene *scene() const { return m_scene; }
    View *view() const { return m_view; }
    LibraryPanel *library() const { return m_library; }
    QString currentPath() const { return m_path; }

    void newDocument(Mode mode, bool example = false);
    bool openFile(const QString &path);
    bool saveTo(const QString &path);
    bool exportFile(const QString &path, bool light = true);

private:
    bool save(bool saveAs);
    void openDialog();
    void exportDialog(const QString &format);
    bool confirmDiscard();
    void documentChanged();
    void updateMode();
    void updateStatus();
    void updateLineColorButton();
    void showMessage(const QString &text);
    void scheduleAutosave();
    void autosave();
    QString autosavePath() const;

    Scene *m_scene;
    View *m_view;
    LibraryPanel *m_library;
    Inspector *m_inspector;
    QLabel *m_subtitle = nullptr;
    QLabel *m_status;
    QLabel *m_message;
    QLabel *m_zoomLabel;
    QPushButton *m_undo;
    QPushButton *m_redo;
    QPushButton *m_numberButton;
    QPushButton *m_addressButton;
    QPushButton *m_lineButton;
    QPushButton *m_lineColorButton;
    QPushButton *m_detailedButton;
    QTimer *m_autosave;
    QTimer *m_messageTimer;
    QString m_path;
    Mode m_mode = Mode::Video;
    bool m_darkExport = false;
};

} // namespace mt::schema
