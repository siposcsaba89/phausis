#pragma once
#include "dockable_widget.h"
#include "ui_coloreditor_widget.h"
#include "control_points_scene.h"
#include <CVLight/cv_light.h>

class ColorParametersWidget : public QObject
{
    Q_OBJECT
Q_SIGNALS:
    void parameterChanged(const cvl::ColorParameters & p);
public:
    ColorParametersWidget(QMainWindow *parent = Q_NULLPTR,
        Qt::WindowFlags flags = 0);
    ~ColorParametersWidget();
    DockableWidget & getDockable();
    void setParameters(const cvl::ColorParameters & p);
private:
    void valueChangedExposure(int value);
    void valueChangedShadows(int value);
    void valueChangedColorTemperature(int value);
    void valueChangedColorTint(int value);
    void valueChangedToneCurve(const ToneCurveParams & p);

    void curveTypeChanged(const QString & text);

private:
    Ui::ColorEditorWidget m_ui_color_editor;
    DockableWidget m_dockable;
    QWidget * m_widget;
    cvl::ColorParameters m_current_parameters;

};