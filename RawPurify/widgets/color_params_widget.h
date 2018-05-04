#pragma once
#include "dockable_widget.h"
#include "ui_coloreditor_widget.h"


class ColorParametersWidget
{
public:
    ColorParametersWidget(QMainWindow *parent = Q_NULLPTR,
        Qt::WindowFlags flags = 0);
    ~ColorParametersWidget();
    DockableWidget & getDockable();
private:
    Ui::ColorEditorWidget m_ui_color_editor;
    DockableWidget m_dockable;
    QWidget * m_widget;
};