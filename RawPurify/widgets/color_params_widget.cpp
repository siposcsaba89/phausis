#include "color_params_widget.h"
#include <cassert>
#include <QGraphicsView>
#include <QMouseEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsItem>
#include <vector>
#include <QRect>
class ToneScene : public QGraphicsScene
{
public:
    ToneScene(int x, int y, int w, int h, QWidget * parent = nullptr)
        :QGraphicsScene(x,y,w,h, parent)
    {

    }

    void reDraw( const QSize& size)
    {
        auto ctrl_pts = getControlPointsUniform();
        setNewSize(size.width(), size.height());
        clear();
        m_control_points.clear();
        setSceneRect(0, 0, size.width(), size.height());
        setControlPointsUniform(ctrl_pts);
    }

    void setNewSize(float w, float h)
    {

    }

    std::vector<QPointF> getControlPointsUniform() const
    {
        std::vector<QPointF> ret(m_control_points.size());
        for (size_t i = 0; i < m_control_points.size(); ++i)
        {
            ret[i] = QPointF((m_control_points[i]->rect().x() + 5) / sceneRect().width(),
                (m_control_points[i]->rect().y() + 5) / sceneRect().height());
        }
        return std::move(ret);
    }

    void setControlPointsUniform(const std::vector<QPointF> & vec)
    {
        for (auto & p : vec)
        {
            QGraphicsEllipseItem * item = new QGraphicsEllipseItem(p.x() * sceneRect().width() - 5,
                p.y() *sceneRect().height() - 5, 10, 10,
                nullptr);
            item->setFlag(QGraphicsItem::ItemIsMovable, true);
            item->setFlag(QGraphicsItem::ItemIsSelectable, true);
            item->setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
            addItem(item);
            m_control_points.push_back(item);
        }
    }

protected:
    virtual void mousePressEvent(QGraphicsSceneMouseEvent *e) override
    {
        printf("mouse pressed %f %f \n", e->scenePos().x(), e->scenePos().y());
        //add
        //update();
        QGraphicsItem * item;
        if (!(item = itemAt(e->scenePos().x(), e->scenePos().y(), QTransform())))
        {
            QGraphicsEllipseItem * item = new QGraphicsEllipseItem(e->scenePos().x() - 5, e->scenePos().y() - 5, 10, 10,
                nullptr);
            //item->setPos(e->scenePos().x(), e->scenePos().y());
            item->setFlag(QGraphicsItem::ItemIsMovable, true);
            item->setFlag(QGraphicsItem::ItemIsSelectable, true);
            item->setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
            
            addItem(item);
            m_control_points.push_back(item);
            m_current = item;
        }
        else
        {
            m_current = item;
        }
        QGraphicsScene::mousePressEvent(e);

    }
    virtual void dragMoveEvent(QGraphicsSceneDragDropEvent *e) override
    {
        printf("mouse drag %f %f \n", e->scenePos().x(), e->scenePos().y());
    }
    virtual void mouseMoveEvent(QGraphicsSceneMouseEvent *e) override
    {
        //printf("mouse move %f %f \n", e->scenePos().x(), e->scenePos().y());
        printf("mouse move %f %f \n", m_current->scenePos().x(), m_current->scenePos().y());
        //auto v = e->scenePos() - e->lastPos();
        //if (m_current)
        //{
        //    m_current->setPos(e->scenePos());
        //}
        
        QGraphicsScene::mouseMoveEvent(e);
    }

private:

    QGraphicsItem * m_current = nullptr;
    std::vector<QGraphicsEllipseItem*> m_control_points;
};

class ToneCurveViewWidget : public QGraphicsView
{
public:
    ToneCurveViewWidget(QWidget * parent) : QGraphicsView(parent),
        m_scene(0,0, 300,300, parent)
    {
        setObjectName(QStringLiteral("tone_curve_view"));
        QSizePolicy sizePolicy2(QSizePolicy::Minimum, QSizePolicy::Minimum);
        sizePolicy2.setHorizontalStretch(0);
        sizePolicy2.setVerticalStretch(0);
        sizePolicy2.setHeightForWidth(sizePolicy().hasHeightForWidth());
        setSizePolicy(sizePolicy2);
        setMinimumSize(QSize(100, 100));
        //m_scene.setMinimumRenderSize(,)
        setScene(&m_scene);
        //m_scene.addEllipse(10, 10, 10, 10);
        //m_scene.addEllipse(20, 20, 10, 10);
    }
    virtual ~ToneCurveViewWidget() {}
protected:
    //virtual void mousePressEvent(QMouseEvent *e) override
    //{
    //    printf("mouse pressed %d %d \n", e->x(), e->y());
    //    //add
    //    m_scene.addEllipse(e->x(), e->y(), 10, 10);
    //    update();
    //}
    void resizeEvent(QResizeEvent *event) override
    {
        printf("resize pressed %d %d \n", event->size().width(), event->size().height());

        QGraphicsView::resizeEvent(event);
        m_scene.reDraw(event->size());
        fitInView(scene()->sceneRect());
        //QGraphicsView::resizeEvent(event);
        ////m_scene.setSceneRect(0, 0, event->size().width(), event->size().height());
        //fitInView(scene()->sceneRect(), Qt::KeepAspectRatio);

    }
private:
    ToneScene m_scene;
};



ColorParametersWidget::ColorParametersWidget(QMainWindow * parent, Qt::WindowFlags flags):
    m_dockable("Colors", parent, flags)
{
    m_widget = new QWidget;
    m_ui_color_editor.setupUi(m_widget);
    m_dockable.setWidget(m_widget);

    QGraphicsView * my_tone_view = nullptr;// new QGraphicsView(m_ui_color_editor.scrollAreaWidgetContents);
    my_tone_view = new ToneCurveViewWidget(m_ui_color_editor.scrollAreaWidgetContents);
    


    auto * res = m_ui_color_editor.scrollAreaWidgetContents->layout()->replaceWidget(
        m_ui_color_editor.tone_curve_view, my_tone_view
    );

    if (res == nullptr)
        assert(false && "no replace");
    delete m_ui_color_editor.tone_curve_view;
    m_ui_color_editor.tone_curve_view = my_tone_view;
}

ColorParametersWidget::~ColorParametersWidget()
{
    delete m_widget;
}

DockableWidget & ColorParametersWidget::getDockable()
{
    return m_dockable;
}
