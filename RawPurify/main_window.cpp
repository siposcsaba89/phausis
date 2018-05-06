#include "main_window.h"


MainWindow::MainWindow()
{
    m_editor_window = new EditorWindow(EditorWindow::CustomSizeHintMap());
    m_browser_window = new BrowserWindow();
    m_tab_widget = new QTabWidget();
    m_tab_widget->addTab(m_browser_window, "Browse");
    m_tab_widget->addTab(m_editor_window, "Edit");
    setCentralWidget(m_tab_widget);
    setBaseSize(QSize(1280, 720));
}

MainWindow::~MainWindow()
{
}
