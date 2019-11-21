#include "color_params_widget.h"
#include "rp_utils.h"
#include <cassert>


ColorParametersWidget::ColorParametersWidget(QMainWindow * parent, Qt::WindowFlags flags):
    m_dockable("Colors", parent, flags)
{
    m_widget = new QWidget;
    m_ui_color_editor.setupUi(m_widget);
    m_dockable.setWidget(m_widget);

    m_my_tone_view = new ToneCurveViewWidget(m_ui_color_editor.scrollAreaWidgetContents);
    
    auto * res = m_ui_color_editor.scrollAreaWidgetContents->layout()->replaceWidget(
        m_ui_color_editor.tone_curve_view, m_my_tone_view
    );

    if (res == nullptr)
        assert(false && "no replace");
    delete m_ui_color_editor.tone_curve_view;
    m_ui_color_editor.tone_curve_view = m_my_tone_view;

   
    connect(m_ui_color_editor.colortemp_slider, &QSlider::valueChanged,
        this, &ColorParametersWidget::valueChangedColorTemperature);
    connect(m_ui_color_editor.colortint_slider, &QSlider::valueChanged,
        this, &ColorParametersWidget::valueChangedColorTint);
    connect(m_ui_color_editor.exposure_slider, &QSlider::valueChanged,
        this, &ColorParametersWidget::valueChangedExposure);
    connect(m_ui_color_editor.shadows_slider, &QSlider::valueChanged,
        this, &ColorParametersWidget::valueChangedShadows);
    connect(m_my_tone_view->getScene(), &ToneScene::valueChanged,
        this, &ColorParametersWidget::valueChangedToneCurve);

    connect(m_ui_color_editor.colortemp_slider, &QSlider::sliderReleased,
        [&]() { emit colorParamsWidgetReleased(); });
    connect(m_ui_color_editor.colortint_slider, &QSlider::sliderReleased,
        [&]() { emit colorParamsWidgetReleased(); });
    connect(m_ui_color_editor.exposure_slider, &QSlider::sliderReleased,
        [&]() { emit colorParamsWidgetReleased(); });
    connect(m_ui_color_editor.shadows_slider, &QSlider::sliderReleased,
        [&]() { emit colorParamsWidgetReleased(); });
    connect(m_my_tone_view->getScene(), &ToneScene::toneSceneReleased,
        [&]() { emit colorParamsWidgetReleased(); });



    void (QComboBox::*mpf)(const QString & text) = &QComboBox::currentIndexChanged; // selects int mf(int)
    connect(m_ui_color_editor.mode_comboBox, mpf,
        this, &ColorParametersWidget::curveTypeChanged);


}

ColorParametersWidget::~ColorParametersWidget()
{
    delete m_widget;
}

DockableWidget & ColorParametersWidget::getDockable()
{
    return m_dockable;
}

void ColorParametersWidget::setParameters(const cvl::ColorParameters & p)
{
    m_current_parameters = p;
    auto setValuBlockSignal = [](QSlider* s, float min, float max, float val)
    {
        int conv_val = rp::convertToInterval(
            min, max,
            val,
            s->minimum(),
            s->maximum()
        );
        s->blockSignals(true);
        s->setValue(conv_val);
        s->blockSignals(false);
    };

    setValuBlockSignal(m_ui_color_editor.exposure_slider, -10.0f, 10.0f, p.exposure);
    setValuBlockSignal(m_ui_color_editor.shadows_slider, -100.0f, 100.0f, p.shadows);
    m_ui_color_editor.colortemp_slider->blockSignals(true);
    m_ui_color_editor.colortemp_slider->setValue((int)p.color_temprature.temperature());
    m_ui_color_editor.colortemp_slider->blockSignals(false);
    setValuBlockSignal(m_ui_color_editor.colortint_slider, -100.0f, 100.0f, (int)p.color_temprature.tint());

    m_my_tone_view->blockSignals(true);
    std::vector<QPointF> vec;
    vec.reserve(p.tone_control_points.size());
    for (auto& v : p.tone_control_points)
        vec.push_back(QPointF(v.x(), v.y()));

    m_my_tone_view->getScene()->setControlPointsUniform(vec);
    m_my_tone_view->blockSignals(false);
}

void ColorParametersWidget::valueChangedExposure(int value)
{
    float scale = 10.0f;
    m_current_parameters.exposure = rp::convertToInterval(
        m_ui_color_editor.exposure_slider->minimum(),
        m_ui_color_editor.exposure_slider->maximum(),
        value, 
        -10.0f, 10.0f);
    printf("exposure changed %f \n", m_current_parameters.exposure);
    emit parameterChanged(m_current_parameters);
}

void ColorParametersWidget::valueChangedShadows(int value)
{
    float scale = 100.0f;
    m_current_parameters.shadows = rp::convertToInterval(
        m_ui_color_editor.shadows_slider->minimum(),
        m_ui_color_editor.shadows_slider->maximum(),
        value,
        -100.0f, 100.0f);

    printf("shadows changed %f \n", m_current_parameters.shadows);
    emit parameterChanged(m_current_parameters);
}

void ColorParametersWidget::valueChangedColorTemperature(int value)
{
    m_current_parameters.color_temprature.setTemperature(value);
    printf("temp changed %f \n", m_current_parameters.color_temprature.temperature());
    emit parameterChanged(m_current_parameters);
}

void ColorParametersWidget::valueChangedColorTint(int value)
{
    float scale = 100.0f;
    m_current_parameters.color_temprature.setTint(rp::convertToInterval(
        m_ui_color_editor.shadows_slider->minimum(),
        m_ui_color_editor.shadows_slider->maximum(),
        value,
        -100.0f, 100.0f));

    m_ui_color_editor.colortint_label->setText(
        ("Color tint (" + to_string_p(m_current_parameters.color_temprature.tint(), 5) + "):").c_str());

    printf("tint changed %f \n", m_current_parameters.color_temprature.tint());
    emit parameterChanged(m_current_parameters);
}
void ColorParametersWidget::valueChangedToneCurve(const ToneCurveParams & p)
{
    printf("tone curve changed %zd \n", p.control_points[0].size());
    auto & ctrl_pts = m_current_parameters.tone_control_points;
    ctrl_pts.resize(p.control_points[0].size() + 2);
    ctrl_pts[0] = { 0.0f, 0.0f };
    for (size_t i = 0; i < p.control_points[0].size(); ++i)
    {
        ctrl_pts[i + 1] = Eigen::Vector2f(p.control_points[0][i].x(), p.control_points[0][i].y());
    }
    ctrl_pts.back() = { 1.0f, 1.0f };

    emit parameterChanged(m_current_parameters);
}
void ColorParametersWidget::curveTypeChanged(const QString & text)
{
    qDebug() << text;
    if (text == "Linear")
    {

    }
    else if (text == "Spline")
    {

    }
    else if (text == "Parameters")
    {

    }
    emit parameterChanged(m_current_parameters);
}
//#include "color_params_widget.moc"