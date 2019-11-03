#pragma once

#include <QMainWindow>

#include "qdockwidget.h"
#include <QFileSystemModel>
#include <QTreeView>
#include <memory>
#include "widgets/dockable_widget.h"
#include <QListView>
#include <QDebug>
#include <QStandardItemModel>
#include <raw_light/raw_light.h>
#include "widgets/image_preview_form.h"

class DirectoryChooser : public QWidget
{
    Q_OBJECT
signals:
    void directorySelectionChanged(const QString & selected_dir);
public:
    DirectoryChooser(QMainWindow * parent, Qt::WindowFlags flags);
    ~DirectoryChooser();
    DockableWidget & getDockable();
private:
    void selectionChanged(const QItemSelection&, const QItemSelection&);
private:
    DockableWidget * m_dockable = nullptr;
    QTreeView * m_dir_tree = nullptr;
    QFileSystemModel model;
};


class ImageThumbnail : public QStandardItem
{
public:
    ImageThumbnail(const QString & file_path);
    QString getName() const;
    virtual ~ImageThumbnail();
    rl::RawFileLoader * getLoader();
private:
    QFileInfo m_info;
    std::unique_ptr<rl::RawFileLoader> m_raw_file_loader;
};

class ImageListView : public QListView
{
    Q_OBJECT
public:
Q_SIGNALS:
    void rawFileSelected(rl::RawFileLoader * raw_loader);
    void rawFileSelectedForProcessing(rl::RawFileLoader * raw_loader);
public:
    ImageListView(QMainWindow * parent);
    virtual ~ImageListView();
    DockableWidget & getDockable();
    void updateDirectory(const QString & directory);
    void handleSelectionForProcessing(const QModelIndex  & idx);


    void handleSelectionChanged(const QItemSelection& selection, const QItemSelection& selection_prev)
    {
        if (!selection.indexes().isEmpty())
        {
            ImageThumbnail * sel_item =
                dynamic_cast<ImageThumbnail*>(m_model->itemFromIndex(selection.indexes().first()));
            emit rawFileSelected(sel_item->getLoader());
        }
    }

public:
    void test1()
    {
        QModelIndex firstIndex = indexAt(QPoint(0, 0));
        //if (firstIndex.isValid()) 
        //{
        //    myList << firstIndex;
        //}
        //foreach(a, this->model()->c)
        //{
        //
        //}
        QStandardItemModel * model2 = dynamic_cast<QStandardItemModel*>(this->model());
        for (int j = 0; j < model2->rowCount(); ++j)
        {
            for (int i = 0; i < model2->columnCount(); ++i)
            {
                QModelIndex firstIndex = model2->item(j, i)->index();
                if (firstIndex.isValid())
                {
                    qDebug() << visualRect(firstIndex);
                    qDebug() << viewport()->rect();
                    qDebug() << QPoint(visualRect(firstIndex).x(), visualRect(firstIndex).y() + visualRect(firstIndex).height() + 1);
                    bool v = viewport()->rect().contains(QPoint(visualRect(firstIndex).x(), visualRect(firstIndex).y())) ||
                        viewport()->rect().contains(QPoint(visualRect(firstIndex).x() + visualRect(firstIndex).width() + 1,
                            visualRect(firstIndex).y() + visualRect(firstIndex).height() + 1));
                    if (v)
                        myList << firstIndex;
                    
                }
            }
        }

        //while (viewport()->rect().contains(QPoint(0, visualRect(firstIndex).y() + visualRect(firstIndex).height() + 1))) 
        //{
        //    while (viewport()->rect().contains(QPoint(visualRect(firstIndex).x(), visualRect(firstIndex).y() + visualRect(firstIndex).height() + 1)))
        //    {
        //        firstIndex = indexAt(QPoint(visualRect(firstIndex).x() + visualRect(firstIndex).width() + 1, 
        //            visualRect(firstIndex).y()));
        //        myList << firstIndex;
        //    }
        //    firstIndex = indexAt(QPoint(0, 
        //        visualRect(firstIndex).y() + visualRect(firstIndex).height() + 1));
        //
        //}
        qDebug() << myList.count() << "are visible";
    }
private:
    DockableWidget * m_dockable = nullptr;
    QList <QModelIndex>myList;
    QStandardItemModel * m_model = nullptr;
};




class BrowserWindow : public QMainWindow
{
    //Q_OBJECT
public:
    explicit BrowserWindow();
    virtual ~BrowserWindow();
    ImageListView * getImageListView();
private:
    void directorySelectionChanged(const QString & directory);
private:
    std::unique_ptr<DirectoryChooser> m_chooser;
    std::unique_ptr<ImageListView> m_image_list_view;
    ImagePreviewForm * m_preview_form = nullptr;
};




//#include <QtGui>
//QList <QModelIndex>myList;
//
//class ListView : public QListView
//{
//    Q_OBJECT
//public:
//    ListView()
//    {
//        QStringListModel *myModel = new QStringListModel(this);
//        QStringList list;
//        list << "a" << "b" << "c" << "d" << "e" << "f" << "g" << "h" << "i" << "j" << "k";
//        myModel->setStringList(list);
//        setModel(myModel);
//        QTimer::singleShot(3000, this, SLOT(test1()));
//    }
//    public slots:
//    void test1()
//    {
//
//        QModelIndex firstIndex = indexAt(QPoint(0, 0));
//        if (firstIndex.isValid()) {
//            myList << firstIndex;
//        } while (viewport()->rect().contains(QPoint(0, visualRect(firstIndex).y() + visualRect(firstIndex).height() + 1))) {
//            firstIndex = indexAt(QPoint(0, visualRect(firstIndex).y() + visualRect(firstIndex).height() + 1));
//            myList << firstIndex;
//        }
//        qDebug() << myList.count() << "are visible";
//    }
//};
//
//#include "main.moc"
//
//int main(int argc, char** argv)
//{
//    QApplication app(argc, argv);
//    ListView window;
//    window.resize(100, 50);
//    window.show();
//    return app.exec();
//
//}