#pragma once
#include <QMouseEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsItem>
#include <vector>
#include <QRect>
#include <QMenu>
#include <QDebug>
#include <CVLight/cv_light.h>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <iomanip>

template <typename T>
std::string to_string_p(const T a_value, const int n = 6)
{
    std::ostringstream out;
    out << std::setprecision(n) << a_value;
    return out.str();
}

struct ToneCurveParams
{
    cvl::LUTCurveType curve_type;
    std::vector<std::vector<QPointF>> control_points;
    bool split_channels;
};

class ToneScene : public QGraphicsScene
{
    Q_OBJECT
public:
    signals:
    void valueChanged(const ToneCurveParams & p);
    void toneSceneReleased();
public:
    ToneScene(int x, int y, int w, int h, QWidget * parent = nullptr);
    
    virtual ~ToneScene();
    
    void reDraw(const QSize& size);
    
    std::vector<QPointF> getControlPointsUniform() const;
    
    void setControlPointsUniform(const std::vector<QPointF> & vec);
    
    QGraphicsEllipseItem * createCotrolPoint(const QPointF & p, 
        const QPointF & scale = QPointF(1.0f, 1.0f));
private:
    void changed();
protected:
    virtual void mousePressEvent(QGraphicsSceneMouseEvent *e) override;

    virtual void mouseReleaseEvent(QGraphicsSceneMouseEvent *e) override;
    
    virtual void mouseMoveEvent(QGraphicsSceneMouseEvent *e) override;
private:
    QGraphicsEllipseItem * m_current = nullptr;
};



class ToneCurveViewWidget : public QGraphicsView
{
public:
    ToneCurveViewWidget(QWidget * parent);
    virtual ~ToneCurveViewWidget();

    ToneScene * getScene();

protected:
    void resizeEvent(QResizeEvent *event) override;
    
private:
    ToneScene m_scene;
};
