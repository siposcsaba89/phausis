#include "control_points_scene.h"

ToneScene::ToneScene(int x, int y, int w, int h, QWidget * parent):
    QGraphicsScene(x, y, w, h, parent)
{
}

ToneScene::~ToneScene()
{
}

void ToneScene::reDraw(const QSize & size)
{
    auto ctrl_pts = getControlPointsUniform();
    clear();
    setSceneRect(0, 0, size.width(), size.height());
    setControlPointsUniform(ctrl_pts);
    changed();
}

void ToneScene::setControlPointsUniform(const std::vector<QPointF>& vec)
{
    clear();
    for (auto & p : vec)
    {
        QPointF transformed(p.x(), 1.0f - p.y());
        createCotrolPoint(transformed, QPointF(sceneRect().size().width(),
            sceneRect().size().height()));
    }
    changed();
}

QGraphicsEllipseItem * ToneScene::createCotrolPoint(const QPointF & p, const QPointF & scale)
{
    QGraphicsEllipseItem * item = new QGraphicsEllipseItem(p.x() * scale.x() - 5,
        p.y() * scale.y() - 5, 10, 10,
        nullptr);
    item->setBrush(QBrush(Qt::red));
    item->setFlag(QGraphicsItem::ItemIsMovable, true);
    item->setFlag(QGraphicsItem::ItemIsSelectable, true);
    item->setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
    addItem(item);
    return item;
}

void ToneScene::mousePressEvent(QGraphicsSceneMouseEvent * e)
{
    {
        if (e->button() == Qt::LeftButton)
        {
            //printf("mouse pressed %f %f \n", e->scenePos().x(), e->scenePos().y());
            QGraphicsItem * item = nullptr;
            if (!(item = itemAt(e->scenePos().x(), e->scenePos().y(), QTransform())) ||
                item->type() != QGraphicsEllipseItem::Type)
            {
                m_current = createCotrolPoint(e->scenePos());
            }
            else if (item->type() == QGraphicsEllipseItem::Type)
            {
                m_current = qgraphicsitem_cast<QGraphicsEllipseItem*>(item);
            }
            else
            {
                m_current = nullptr;
            }
            QGraphicsScene::mousePressEvent(e);
        }
        else if (e->button() == Qt::RightButton)
        {
            QGraphicsItem * item = nullptr;
            if ((item = itemAt(e->scenePos().x(), e->scenePos().y(), QTransform())) &&
                item->type() == QGraphicsEllipseItem::Type)
            {
                removeItem(item);
                delete item;
            }
            m_current = nullptr;
        }
        changed();
    }
}

void ToneScene::mouseReleaseEvent(QGraphicsSceneMouseEvent * e)
{
    if (e->button() == Qt::LeftButton)
    {
        if (m_current)
        {
            auto m = m_current->mapToScene(m_current->rect());
            //qDebug() << m;
            if (!(m[0].x() + 5 > 0 &&
                m[0].y() + 5 > 0 &&
                m[0].x() + 5 < sceneRect().width() &&
                m[0].y() + 5 < sceneRect().height()))
            {
                removeItem(m_current);
                delete m_current;
                m_current = nullptr;
                changed();
            }
        }
        emit toneSceneReleased();
        QGraphicsScene::mouseReleaseEvent(e);
    }

}

void ToneScene::mouseMoveEvent(QGraphicsSceneMouseEvent * e)
{
    QGraphicsScene::mouseMoveEvent(e);
    if (m_current)
        changed();
}

void ToneScene::changed()
{
    ToneCurveParams params;

    ///update control points
    //printf("Changed \n");
    params.control_points.resize(1);
    params.control_points[0] = getControlPointsUniform();
    auto & ctrp_pts = params.control_points[0];
    std::sort(ctrp_pts.begin(), ctrp_pts.end(), [](const QPointF & v1,
        const QPointF & v2) -> bool {return v1.x() < v2.x(); });

    QPainterPath curve;
    float scalex = sceneRect().width();
    float scaley = sceneRect().height();

    curve.moveTo(QPointF(0.0f, scaley));
    for (int i = 0; i < int(ctrp_pts.size()); ++i)
    {
        curve.lineTo(QPointF(scalex * ctrp_pts[i].x(), scaley * (1 - ctrp_pts[i].y())));
    }
    curve.lineTo(QPointF(scalex, 0));
    QGraphicsPathItem * curve_item = nullptr;
    foreach(QGraphicsItem * it, this->items())
    {
        if (it->type() == QGraphicsPathItem::Type)
        {
            curve_item = qgraphicsitem_cast<QGraphicsPathItem*>(it);
        }
    }

    if (curve_item)
    {
        removeItem(curve_item);
        delete curve_item;
    }
    curve_item = new QGraphicsPathItem(curve);
    curve_item->setZValue(-10);
    curve_item->setPen(QPen(Qt::yellow));
    addItem(curve_item);
    emit valueChanged(params);
}

std::vector<QPointF> ToneScene::getControlPointsUniform() const
{
    auto pts = items();
    std::vector<QPointF> ret;
    ret.reserve(pts.size());
    foreach(QGraphicsItem * it, pts)
    {
        if (it->type() == QGraphicsEllipseItem::Type)
        {
            auto a = qgraphicsitem_cast<QGraphicsEllipseItem*>(it);
            //qDebug() << a->pos() << a->scenePos() << a->rect();
            auto m = a->mapToScene(a->rect());
            //qDebug() << m;
            if (m[0].x() + 5 > 0 &&
                m[0].y() + 5 > 0 &&
                m[0].x() + 5 < sceneRect().width() &&
                m[0].y() + 5 < sceneRect().height())
            {
                ret.push_back(QPointF((m[0].x() + 5) / sceneRect().width(),
                    1.0f - (m[0].y() + 5) / sceneRect().height()));
            }
        }
    }
    return std::move(ret);
}

ToneCurveViewWidget::ToneCurveViewWidget(QWidget * parent):
    QGraphicsView(parent), m_scene(0, 0, 300, 300, parent)
{
    setObjectName(QStringLiteral("tone_curve_view"));
    QSizePolicy sizePolicy2(QSizePolicy::Minimum, QSizePolicy::Minimum);
    sizePolicy2.setHorizontalStretch(0);
    sizePolicy2.setVerticalStretch(0);
    sizePolicy2.setHeightForWidth(sizePolicy().hasHeightForWidth());
    setSizePolicy(sizePolicy2);
    setMinimumSize(QSize(200, 200));
    setMaximumSize(600, 600);
    setScene(&m_scene);
    setContextMenuPolicy(Qt::PreventContextMenu);
}

ToneCurveViewWidget::~ToneCurveViewWidget()
{
}

ToneScene * ToneCurveViewWidget::getScene()
{
    return &m_scene;
}

void ToneCurveViewWidget::resizeEvent(QResizeEvent * event)
{
    QSize s(event->size().width(), event->size().width());

    setMinimumSize(s);
    QGraphicsView::resizeEvent(event);

    m_scene.reDraw(event->size());
    fitInView(scene()->sceneRect());
}
