#include "color_params_widget.h"
#include "rp_utils.h"
#include <cassert>


ColorParametersWidget::ColorParametersWidget(QMainWindow * parent, Qt::WindowFlags flags):
    m_dockable("Colors", parent, flags)
{
    m_widget = new QWidget;
    m_ui_color_editor.setupUi(m_widget);
    m_dockable.setWidget(m_widget);

    ToneCurveViewWidget * my_tone_view = nullptr;// new QGraphicsView(m_ui_color_editor.scrollAreaWidgetContents);
    my_tone_view = new ToneCurveViewWidget(m_ui_color_editor.scrollAreaWidgetContents);
    
    auto * res = m_ui_color_editor.scrollAreaWidgetContents->layout()->replaceWidget(
        m_ui_color_editor.tone_curve_view, my_tone_view
    );

    if (res == nullptr)
        assert(false && "no replace");
    delete m_ui_color_editor.tone_curve_view;
    m_ui_color_editor.tone_curve_view = my_tone_view;

   
    connect(m_ui_color_editor.colortemp_slider, &QSlider::valueChanged,
        this, &ColorParametersWidget::valueChangedColorTemperature);
    connect(m_ui_color_editor.colortint_slider, &QSlider::valueChanged,
        this, &ColorParametersWidget::valueChangedColorTint);
    connect(m_ui_color_editor.exposure_slider, &QSlider::valueChanged,
        this, &ColorParametersWidget::valueChangedExposure);
    connect(m_ui_color_editor.shadows_slider, &QSlider::valueChanged,
        this, &ColorParametersWidget::valueChangedShadows);
    connect(my_tone_view->getScene(), &ToneScene::valueChanged,
        this, &ColorParametersWidget::valueChangedToneCurve);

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
}

void ColorParametersWidget::valueChangedExposure(int value)
{
    float scale = 10.0f;
    m_current_parameters.exposure = rp::convertToInterval(
        m_ui_color_editor.colortint_slider->minimum(),
        m_ui_color_editor.colortint_slider->maximum(), 
        value, 
        -10.0f, 10.0f);
    printf("exposure changed %f \n", m_current_parameters.exposure);
    emit parameterChanged(m_current_parameters);
}

void ColorParametersWidget::valueChangedShadows(int value)
{
    float scale = 100.0f;
    float norm_val =
        float(value) / m_ui_color_editor.colortint_slider->maximum();
    m_current_parameters.shadows = scale * (2 * (norm_val - 0.5f));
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
    float norm_val = 
        float(value) / m_ui_color_editor.colortint_slider->maximum();
    m_current_parameters.color_temprature.setTint(scale * (2 * (norm_val - 0.5f)));
    m_ui_color_editor.colortint_label->setText(
        ("Color tint (" + to_string_p(m_current_parameters.color_temprature.tint(), 5) + "):").c_str());

    printf("tint changed %f \n", m_current_parameters.color_temprature.tint());
    emit parameterChanged(m_current_parameters);
}
void ColorParametersWidget::valueChangedToneCurve(const ToneCurveParams & p)
{
    printf("tone curve changed %zd \n", p.control_points[0].size());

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