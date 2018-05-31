#include "browser_window.h"
#include "widgets/glwidget.h"
#include <QGridLayout>
#include <QHeaderView>
#include <QStringListModel>
#include <QStandardItemModel>
#include <QTimer>

BrowserWindow::BrowserWindow()
{
    m_preview_form = new ImagePreviewForm(this);
    //QOpenGLContext* mainGLContext = new QOpenGLContext(widget);    
    setCentralWidget(m_preview_form);


    m_chooser.reset(new DirectoryChooser(this, Qt::WindowFlags(0)));
    addDockWidget(Qt::RightDockWidgetArea, &m_chooser->getDockable());

    m_image_list_view.reset(new ImageListView(this));
    //m_image_list_view->setSizeHint(QSize(200, 300));
    addDockWidget(Qt::BottomDockWidgetArea, &m_image_list_view->getDockable());




    connect(m_chooser.get(), &DirectoryChooser::directorySelectionChanged,
        this, &BrowserWindow::directorySelectionChanged);
    connect(m_image_list_view.get(), &ImageListView::rawFileSelected,
        m_preview_form, &ImagePreviewForm::setImage);

}

BrowserWindow::~BrowserWindow()
{
}

ImageListView * BrowserWindow::getImageListView()
{
    return m_image_list_view.get();
}

void BrowserWindow::directorySelectionChanged(const QString & directory)
{
    qDebug() << "Item selection changed " << directory;
    m_image_list_view->updateDirectory(directory);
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
    this->setLayoutMode(QListView::LayoutMode::Batched);
    this->setViewMode(QListView::IconMode);
    this->setResizeMode(QListView::Adjust);

    setFlow(QListView::TopToBottom);

    m_dockable = new DockableWidget("Images", parent, Qt::WindowFlags(0));
    m_dockable->setWidget(this);

    m_model = new QStandardItemModel(this);

    //QImage image("g:/Pictures/2017.10.29_Margitsziget/IMG_0610.JPG");
    //QImage scaled = image.scaled(QSize(300, 300), Qt::KeepAspectRatio);
    //for (int k = 0; k < 1000; ++k)
    //{
    //    QStandardItem *item = new QStandardItem("alma");
    //    qDebug() << item->sizeHint();
    //    item->setSizeHint(QSize(-1, -1));
    //
    //    if (k % 2)
    //    {
    //        item->setToolTip("alma");
    //        item->setData(QVariant(QPixmap::fromImage(scaled)), Qt::DecorationRole);
    //    }
    //    model->setItem(k, item);
    //}
    setModel(m_model);
    setContextMenuPolicy(Qt::PreventContextMenu);
    QTimer::singleShot(4000, this, &ImageListView::test1);


    connect(
        selectionModel(), &QItemSelectionModel::selectionChanged,
        this, &ImageListView::handleSelectionChanged);

    connect(
        this,&ImageListView::doubleClicked,
        this, &ImageListView::handleSelectionForProcessing);

}

ImageListView::~ImageListView()
{
}

DockableWidget & ImageListView::getDockable()
{
    return *m_dockable;
}

void ImageListView::updateDirectory(const QString & directory)
{

    m_model->clear();
    QDirIterator it(directory, QStringList() << "*.dng", QDir::Files);
    int k = 0;
    while (it.hasNext())
    {
        ImageThumbnail *item = new ImageThumbnail(it.next());
        m_model->setItem(k++, item);
    }

}

void ImageListView::handleSelectionForProcessing(const QModelIndex & idx)
{
    ImageThumbnail * sel_item =
        dynamic_cast<ImageThumbnail*>(m_model->itemFromIndex(idx));
    emit rawFileSelectedForProcessing(sel_item->getLoader());
}


ImageThumbnail::ImageThumbnail(const QString & path):
    m_info(path)
{
    const int icon_size = 200;

    this->setText(m_info.fileName());
    this->setEditable(false);
    m_raw_file_loader.reset(new rl::RawFileLoader());
    m_raw_file_loader->parse(path.toStdString());
    int w, h;
    m_raw_file_loader->getPreviewSize(w, h, icon_size);
    //cv::Mat img;
    //m_raw_file_loader->readPreview(img, 300);

    QSize s(w,h);
    auto ss = s.scaled(QSize(icon_size, icon_size), Qt::KeepAspectRatio);

    //QImage image = QImage((uchar*)img.data, img.cols, img.rows, (int)img.step, QImage::Format_RGB888);
    //QImage scaled = image.scaled(QSize(300, 300), Qt::KeepAspectRatio);

    setToolTip("alma"); // raw info
                        //setData(QVariant(QPixmap::fromImage(scaled)), Qt::DecorationRole);
    setData(QVariant(QPixmap(ss)), Qt::DecorationRole);

}

QString ImageThumbnail::getName() const
{
    return m_info.fileName();
}

ImageThumbnail::~ImageThumbnail()
{
}

rl::RawFileLoader * ImageThumbnail::getLoader()
{
    return m_raw_file_loader.get();
}
