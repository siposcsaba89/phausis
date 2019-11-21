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

    connect(m_browser_window->getImageListView(), &ImageListView::rawFileSelectedForProcessing,
        this, &MainWindow::openForProcessing);

    QFile f(":qdarkstyle/style.qss");
    if (!f.exists())
    {
        printf("Unable to set stylesheet, file not found\n");
    }
    else
    {
        f.open(QFile::ReadOnly | QFile::Text);
        QTextStream ts(&f);
        qApp->setStyleSheet(ts.readAll());
    }

}

MainWindow::~MainWindow()
{
}

void MainWindow::openForProcessing(rl::RawFileLoader * raw_loader)
{
    if (m_tab_widget->currentIndex() == 0)
        m_tab_widget->setCurrentIndex(1);
    m_editor_window->openForProcessing(raw_loader);
}
