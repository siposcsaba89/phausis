#include "browser_window.h"
#include "widgets/glwidget.h"
#include <QGridLayout>
#include <QHeaderView>
#include <QStringListModel>
#include <QStandardItemModel>

BrowserWindow::BrowserWindow()
{
    m_chooser.reset(new DirectoryChooser(this, Qt::WindowFlags(0)));
    addDockWidget(Qt::RightDockWidgetArea, &m_chooser->getDockable());

    m_image_list_view.reset(new ImageListView(this));
    addDockWidget(Qt::BottomDockWidgetArea, &m_image_list_view->getDockable());



    GLWidget* widget = new GLWidget;
    //QOpenGLContext* mainGLContext = new QOpenGLContext(widget);
    QOpenGLContext* mainGLContext = widget->context();

    widget->setMinimumSize(400, 205);
    setCentralWidget(widget);
    widget->setAutoFillBackground(false);

    connect(m_chooser.get(), &DirectoryChooser::directorySelectionChanged,
        this, &BrowserWindow::directorySelectionChanged);
}

BrowserWindow::~BrowserWindow()
{
}

void BrowserWindow::directorySelectionChanged(const QString & directory)
{
    qDebug() << "Item selection changed " << directory;
}



DirectoryChooser::DirectoryChooser(QMainWindow * parent, Qt::WindowFlags flags)
{
    m_dockable = new DockableWidget("Direcotry Chooser", parent, flags);
    QGridLayout *gridLayout = new QGridLayout(this);
    gridLayout->setSpacing(0);
    gridLayout->setObjectName(QStringLiteral("gridLayout"));
    gridLayout->setContentsMargins(3, 3, 3, 3);

    model.setRootPath("");
    model.setFilter(QDir::Dirs | QDir::Drives | QDir::NoDotAndDotDot | QDir::AllDirs);
    m_dir_tree = new QTreeView(this);
    m_dir_tree->setModel(&model);
    
    gridLayout->addWidget(m_dir_tree);

    // Demonstrating look and feel features
    m_dir_tree->setAnimated(true);
    m_dir_tree->setIndentation(20);
    m_dir_tree->setSortingEnabled(true);
    m_dir_tree->setAutoScroll(true);
    m_dir_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_dir_tree->header()->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_dir_tree->setAlternatingRowColors(true);
    m_dir_tree->sortByColumn(0, Qt::AscendingOrder);
    m_dir_tree->header()->setStretchLastSection(false);
    m_dir_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch); //! qt5 api change 
    m_dir_tree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);


    for (int i = 1; i < model.columnCount(); ++i)
        m_dir_tree->hideColumn(i);

    m_dir_tree->setWindowTitle(QObject::tr("Dir View"));
    m_dir_tree->show();
    m_dockable->setWidget(this);


    connect(m_dir_tree->selectionModel(), 
        &QItemSelectionModel::selectionChanged, 
        this, 
        &DirectoryChooser::selectionChanged);

}

DirectoryChooser::~DirectoryChooser()
{
}

inline DockableWidget & DirectoryChooser::getDockable()
{
    return *m_dockable;
}

void DirectoryChooser::selectionChanged(const QItemSelection & prev, const QItemSelection & curr)
{
    emit directorySelectionChanged(model.filePath(prev.indexes().first()));
}

ImageListView::ImageListView(QMainWindow * parent) : QListView(parent)
{
    this->setLayoutMode(QListView::LayoutMode::SinglePass);
    this->setViewMode(QListView::IconMode);
    
    setFlow(QListView::LeftToRight);
    //QGridLayout *gridLayout = new QGridLayout(this);
    //gridLayout->setSpacing(0);
    //gridLayout->setObjectName(QStringLiteral("gridLayout"));
    //gridLayout->setContentsMargins(3, 3, 3, 3);
    //setLayout(gridLayout);

    m_dockable = new DockableWidget("Images", parent, Qt::WindowFlags(0));
    m_dockable->setWidget(this);
    QStandardItemModel *model = new QStandardItemModel(this);

    QImage image("g:/Pictures/2017.10.29_Margitsziget/IMG_0610.JPG");
    QImage scaled = image.scaled(QSize(300, 300), Qt::KeepAspectRatio);
    QStandardItem *item = new QStandardItem();
    item->setData(QVariant(QPixmap::fromImage(scaled)), Qt::DecorationRole);

    for (int k = 0; k < 1000; ++k)
    {
        model->setItem(k, item->clone());
    }
    model->setColumnCount(10);

    setModel(model);
    //QTimer::singleShot(3000, this, SLOT(test1()));
    setContextMenuPolicy(Qt::PreventContextMenu);
}

ImageListView::~ImageListView()
{
}

DockableWidget & ImageListView::getDockable()
{
    return *m_dockable;
}
