#pragma once

#include <QMainWindow>
#include <QTabWidget>

#include <browser_window.h>
#include <editor_window.h>

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    MainWindow();
    virtual ~MainWindow();
private:
    void openForProcessing(rl::RawFileLoader * raw_loader);
private:
    QTabWidget * m_tab_widget = nullptr;
    EditorWindow * m_editor_window = nullptr;
    BrowserWindow * m_browser_window = nullptr;
};