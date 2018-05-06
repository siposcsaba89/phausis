#pragma once

#include <QMainWindow>

#include "qdockwidget.h"
#include <QFileSystemModel>
#include <QTreeView>
#include <memory>
#include "widgets/dockable_widget.h"
#include <QListView>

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


class ImageListView : public QListView
{
    Q_OBJECT
public:
    ImageListView(QMainWindow * parent);
    virtual ~ImageListView();
    DockableWidget & getDockable();
public:
    void test1()
    {
        
        //QModelIndex firstIndex = indexAt(QPoint(0, 0));
        //if (firstIndex.isValid()) {
        //    myList << firstIndex;
        //} while (viewport()->rect().contains(QPoint(0, visualRect(firstIndex).y() + visualRect(firstIndex).height() + 1))) {
        //    firstIndex = indexAt(QPoint(0, visualRect(firstIndex).y() + visualRect(firstIndex).height() + 1));
        //    myList << firstIndex;
        //}
        //qDebug() << myList.count() << "are visible";
    }
private:
    DockableWidget * m_dockable = nullptr;
};




class BrowserWindow : public QMainWindow
{
    //Q_OBJECT
public:
    explicit BrowserWindow();
    virtual ~BrowserWindow();
private:
    void directorySelectionChanged(const QString & directory);
private:
    std::unique_ptr<DirectoryChooser> m_chooser;
    std::unique_ptr<ImageListView> m_image_list_view;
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