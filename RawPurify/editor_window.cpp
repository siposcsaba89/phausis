/****************************************************************************
**
** Copyright (C) 2016 The Qt Company Ltd.
** Contact: https://www.qt.io/licensing/
**
** This file is part of the demonstration applications of the Qt Toolkit.
**
** $QT_BEGIN_LICENSE:BSD$
** Commercial License Usage
** Licensees holding valid commercial Qt licenses may use this file in
** accordance with the commercial license agreement provided with the
** Software or, alternatively, in accordance with the terms contained in
** a written agreement between you and The Qt Company. For licensing terms
** and conditions see https://www.qt.io/terms-conditions. For further
** information use the contact form at https://www.qt.io/contact-us.
**
** BSD License Usage
** Alternatively, you may use this file under the terms of the BSD license
** as follows:
**
** "Redistribution and use in source and binary forms, with or without
** modification, are permitted provided that the following conditions are
** met:
**   * Redistributions of source code must retain the above copyright
**     notice, this list of conditions and the following disclaimer.
**   * Redistributions in binary form must reproduce the above copyright
**     notice, this list of conditions and the following disclaimer in
**     the documentation and/or other materials provided with the
**     distribution.
**   * Neither the name of The Qt Company Ltd nor the names of its
**     contributors may be used to endorse or promote products derived
**     from this software without specific prior written permission.
**
**
** THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
** "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
** LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
** A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
** OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
** SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
** LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
** DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
** THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
** (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
** OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE."
**
** $QT_END_LICENSE$
**
****************************************************************************/

#include "editor_window.h"
#include "widgets/dockable_widget.h"
#include "ui_coloreditor_widget.h"

//#include "widgets/toolbar.h"
#include "widgets/preview_widget.h"
#include <iostream>

#include <QAction>
#include <QLayout>
#include <QMenu>
#include <QMenuBar>
#include <QStatusBar>
#include <qopenglcontext.h>
#include <QFile>
#include <QDataStream>
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QApplication>
#include <QPainter>
#include <QMouseEvent>
#include <QLineEdit>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QTextEdit>
#include <QDebug>

static const char message[] =
    "<p><b>Qt Main Window Example</b></p>"

    "<p>This is a demonstration of the QMainWindow, QToolBar and "
    "QDockWidget classes.</p>"

    "<p>The tool bar and dock widgets can be dragged around and rearranged "
    "using the mouse or via the menu.</p>"

    "<p>Each dock widget contains a colored frame and a context "
    "(right-click) menu.</p>"

#ifdef Q_OS_MAC
    "<p>On OS X, the \"Black\" dock widget has been created as a "
    "<em>Drawer</em>, which is a special kind of QDockWidget.</p>"
#endif
    ;


#if WIN32
#include <QtPlatformHeaders/QWGLNativeContext>
#else
#include <QtPlatformHeaders/QGLXNativeContext>
#endif

Q_DECLARE_METATYPE(QDockWidget::DockWidgetFeatures)

EditorWindow::EditorWindow(const CustomSizeHintMap &customSizeHints,
                       QWidget *parent, Qt::WindowFlags flags)
    : QMainWindow(parent, flags)
{

    QSurfaceFormat fmt;
    fmt.setDepthBufferSize(16);
    fmt.setSamples(4);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(fmt);


    setObjectName("EditorWindow");
    setWindowTitle("PixelLight - Edit");



    m_image_preview = new PreviewWidget();
    m_image_preview->setMinimumSize(400, 205);
    setCentralWidget(m_image_preview);
    m_image_preview->setAutoFillBackground(false);
    //QOpenGLContext* mainGLContext = new QOpenGLContext(widget);
    setupToolBar();
    setupMenuBar();
    setupDockWidgets(customSizeHints);

    statusBar()->showMessage(tr("Status Bar"));

    connect(m_image_preview, &PreviewWidget::glInitialized, this, &EditorWindow::initializeCompute);
    connect(m_color_params_widget.get(), &ColorParametersWidget::parameterChanged,
        this, &EditorWindow::parameterChanged);
}

void EditorWindow::actionTriggered(QAction *action)
{
    qDebug("action '%s' triggered", action->text().toLocal8Bit().data());
}

void EditorWindow::setupToolBar()
{
#ifdef Q_OS_OSX
    setUnifiedTitleAndToolBarOnMac(true);
#endif

    //for (int i = 0; i < 1; ++i) {
    //    ToolBar *tb = new ToolBar(QString::fromLatin1("Tool Bar %1").arg(i + 1), this);
    //    toolBars.append(tb);
    //    addToolBar(tb);
    //}
}

void EditorWindow::setupMenuBar()
{
    QMenu *menu = menuBar()->addMenu(tr("&File"));

    menu->addAction(tr("Save layout..."), this, &EditorWindow::saveLayout);
    menu->addAction(tr("Load layout..."), this, &EditorWindow::loadLayout);
    menu->addAction(tr("Switch layout direction"),this, &EditorWindow::switchLayoutDirection);

    menu->addSeparator();
    menu->addAction(tr("&Quit"), this, &QWidget::close);

    m_main_window_menu = menuBar()->addMenu(tr("Main window"));

    QAction *action = m_main_window_menu->addAction(tr("Animated docks"));
    action->setCheckable(true);
    action->setChecked(dockOptions() & AnimatedDocks);
    connect(action, &QAction::toggled, this, &EditorWindow::setDockOptions);

    action = m_main_window_menu->addAction(tr("Allow nested docks"));
    action->setCheckable(true);
    action->setChecked(dockOptions() & AllowNestedDocks);
    connect(action, &QAction::toggled, this, &EditorWindow::setDockOptions);

    action = m_main_window_menu->addAction(tr("Allow tabbed docks"));
    action->setCheckable(true);
    action->setChecked(dockOptions() & AllowTabbedDocks);
    connect(action, &QAction::toggled, this, &EditorWindow::setDockOptions);

    action = m_main_window_menu->addAction(tr("Force tabbed docks"));
    action->setCheckable(true);
    action->setChecked(dockOptions() & ForceTabbedDocks);
    connect(action, &QAction::toggled, this, &EditorWindow::setDockOptions);

    action = m_main_window_menu->addAction(tr("Vertical tabs"));
    action->setCheckable(true);
    action->setChecked(dockOptions() & VerticalTabs);
    connect(action, &QAction::toggled, this, &EditorWindow::setDockOptions);

    action = m_main_window_menu->addAction(tr("Grouped dragging"));
    action->setCheckable(true);
    action->setChecked(dockOptions() & GroupedDragging);
    connect(action, &QAction::toggled, this, &EditorWindow::setDockOptions);

    //QMenu *toolBarMenu = menuBar()->addMenu(tr("Tool bars"));
    //for (int i = 0; i < toolBars.count(); ++i)
    //    toolBarMenu->addMenu(toolBars.at(i)->toolbarMenu());

#ifdef Q_OS_OSX
    toolBarMenu->addSeparator();

    action = toolBarMenu->addAction(tr("Unified"));
    action->setCheckable(true);
    action->setChecked(unifiedTitleAndToolBarOnMac());
    connect(action, &QAction::toggled, this, &QMainWindow::setUnifiedTitleAndToolBarOnMac);
#endif

    m_dock_widget_menu = menuBar()->addMenu(tr("&Dock Widgets"));
}

void EditorWindow::setDockOptions()
{
    DockOptions opts;
    QList<QAction*> actions = m_main_window_menu->actions();

    if (actions.at(0)->isChecked())
        opts |= AnimatedDocks;
    if (actions.at(1)->isChecked())
        opts |= AllowNestedDocks;
    if (actions.at(2)->isChecked())
        opts |= AllowTabbedDocks;
    if (actions.at(3)->isChecked())
        opts |= ForceTabbedDocks;
    if (actions.at(4)->isChecked())
        opts |= VerticalTabs;
    if (actions.at(5)->isChecked())
        opts |= GroupedDragging;

    QMainWindow::setDockOptions(opts);
}

void EditorWindow::openForProcessing(rl::RawFileLoader * raw_loader)
{
    //get data
    //init gpu memory memory
    //initMemory();
    /// create processing piplline



    //initProcess(raw_loader);
    //
    //if (m_processing_data.user_cam_prof.color_params.tone_control_points.size() >= 2)
    //    cvl::calculateLookUpTable(m_processing_data.user_cam_prof.color_params.tone_control_points,
    //        m_tone_table);
    //
    //m_color_params.exposure = 0;
    //m_color_params.shadows = 0;
    //m_color_params.color_temprature =
    //    m_processing_data.user_cam_prof.color_params.color_temprature;
    //m_processing_data.user_cam_prof.updateToneTable(*m_ctx,
    //    m_tone_table);
    //m_processing_data.need_processing = true;
    //
    //
    //
    //m_raw_img = &raw_loader->getRawImage();
    //m_color_params_widget->setParameters(m_color_params);
    //parameterChanged(m_color_params);
}

void EditorWindow::initProcess(rl::RawFileLoader * loader)
{
    //loader->open(m_ctx);
    //const auto & raw_img = loader->getRawImage();
    //auto & prof = raw_img.camera_profiles[0];
    //
    //if (raw_img.has_cam_neutral)
    //{
    //    m_processing_data.user_cam_prof.color_params.color_temprature.xyWite = cvl::cameraNeutralToXy(raw_img.camera_neutral,
    //        prof.T_ColorMatrices[0],
    //        prof.T_ColorMatrices[1],
    //        prof.calibration_temperatures[0],
    //        prof.calibration_temperatures[1]);
    //}
    //else
    //{
    //    m_processing_data.user_cam_prof.color_params.color_temprature.xyWite = Eigen::Vector2f(0.33242f, 0.34743f);
    //}
    //
    //m_processing_data.user_cam_prof.updateCameraProfile(prof, *m_ctx, raw_img.stage3_gain,
    //    raw_img.shadow_scale, m_processing_data.user_cam_prof.color_params.color_temprature.xyWite,
    //    m_color_params.exposure, m_color_params.shadows);
    //
    //
    //m_processing_data.d_RGB_cam.reset(
    //    m_ctx->createBuffer(3 * 3 * sizeof(float),
    //        napalm::MEM_FLAG_READ_ONLY));
    //m_processing_data.d_Final_RGB.reset(
    //    m_ctx->createBuffer(3 * 3 * sizeof(float),
    //        napalm::MEM_FLAG_READ_ONLY));
    //
    //if (!raw_img.linearization_info.linearization_table.empty())
    //    m_processing_data.d_lut.reset(
    //        m_ctx->createBuffer(
    //            raw_img.linearization_info.linearization_table.size() * 2,
    //            napalm::MEM_FLAG_READ_ONLY,
    //            (void*)raw_img.linearization_info.linearization_table.data())
    //    );
    //
    //m_processing_data.d_raw_img.reset(m_ctx->createImg(
    //    napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
    //        raw_img.mosaic_info.data_format),
    //    napalm::ImgRegion(raw_img.bounds.w, raw_img.bounds.h),
    //    napalm::MEM_FLAG_READ_WRITE));
    //
    ////upload
    //m_processing_data.d_raw_img->write(raw_img.img_data, napalm::SYNC_MODE_ASYNC);
    //
    //
    //m_processing_data.d_raw_img_linearized.reset(m_ctx->createImg(
    //    napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
    //        raw_img.mosaic_info.data_format),
    //    napalm::ImgRegion(raw_img.linearization_info.active_area.w,
    //        raw_img.linearization_info.active_area.h),
    //    napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));
    //
    //
    //m_processing_data.d_rgba_img_demosaiced.reset(m_ctx->createImg(
    //    napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
    //        raw_img.mosaic_info.data_format),
    //    napalm::ImgRegion(raw_img.linearization_info.active_area.w,
    //        raw_img.linearization_info.active_area.h),
    //    napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));
    //
    //Eigen::Vector2i sensor_size(raw_img.linearization_info.active_area.w,
    //    raw_img.linearization_info.active_area.h);
    //
    //
    //Eigen::Vector2i prev_size = m_image_preview->getPreviewSize(sensor_size);
    //
    //m_processing_data.d_T_Sensor_Preview.reset(
    //    m_ctx->createBuffer(3 * 3 * sizeof(float),
    //        napalm::MEM_FLAG_READ_ONLY));
    //Eigen::Matrix3f T_Sensor_Preview = m_image_preview->T_Sensor_Preview(sensor_size).inverse().transpose();
    //m_processing_data.d_T_Sensor_Preview->write(
    //    T_Sensor_Preview.data(), napalm::SYNC_MODE_ASYNC);
    //
    //for (int i = 0; i < 3; ++i)
    //{
    //    m_processing_data.d_rgba_img[i].reset(m_ctx->createImg(
    //        napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
    //            raw_img.mosaic_info.data_format),
    //        napalm::ImgRegion(prev_size.x(),
    //            prev_size.y()),
    //        napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));
    //}
    //
    //
    //if (!raw_img.mosaic_info.color_table.empty())
    //{
    //    m_processing_data.d_bayer_pattern_matrix.reset(m_ctx->createBuffer(
    //        raw_img.mosaic_info.color_table.table_data.size(),
    //        napalm::MEM_FLAG_READ_ONLY | napalm::MEM_FLAG_USE_HOST_PTR,
    //        (void*)raw_img.mosaic_info.color_table.data()));
    //
    //}
    //
    ////Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();
    //Eigen::Matrix3f T_RGB_cam = (m_processing_data.user_cam_prof.T_RGB_Cam).transpose();
    //Eigen::Matrix3f T_FINAL_RGB = (m_processing_data.user_cam_prof.T_Final_RGB).transpose();
    //m_processing_data.d_RGB_cam->write(T_RGB_cam.data(), napalm::SYNC_MODE_ASYNC);
    //m_processing_data.d_Final_RGB->write(T_FINAL_RGB.data(), napalm::SYNC_MODE_ASYNC);
    //m_processing_data.linearization_info = raw_img.linearization_info;
    //m_processing_data.mosaic_info = raw_img.mosaic_info;
    //m_color_params.gain = raw_img.stage3_gain;
    //m_processing_data.cam_prof = raw_img.camera_profiles[0];
    //
    //m_color_params.shadow_scale = raw_img.shadow_scale;
    ///// finish operations
    //m_ctx->finish(0);
    //
    //m_processing_data.d_raw_img_linearized->mapGLImage();
    //m_processing_data.d_rgba_img_demosaiced->mapGLImage();
    //(*m_linearize)(
    //    m_processing_data.d_raw_img.get(),
    //    m_processing_data.d_raw_img_linearized.get(),
    //    m_processing_data.linearization_info,
    //    m_processing_data.d_lut.get(),
    //    m_processing_data.d_rgba_img_demosaiced.get(),
    //    m_processing_data.mosaic_info,
    //    cvl::DEMOSAIC_METHOD_DFPD,
    //    m_processing_data.d_bayer_pattern_matrix.get(),
    //    0);
    //m_processing_data.d_raw_img_linearized->unmapGLImage();
    //m_processing_data.d_rgba_img_demosaiced->unmapGLImage();
}

void EditorWindow::initAlgorithms()
{
    m_linearize.reset(new cvl::RGBLinearize(*m_ctx));
    m_hsv_correction.reset(new cvl::HSVCorrection(*m_ctx));
    m_tone_mapping.reset(new cvl::ToneMapping(*m_ctx));
}

void EditorWindow::process(const cvl::ColorParameters & params, const cvl::CameraProfile & cam_prof)
{
    //if (m_processing_data.need_processing)
    //{
    //    m_processing_data.user_cam_prof.updateCameraProfile(cam_prof,
    //        *m_ctx, params.gain,
    //        params.shadow_scale, cvl::ColorTemperature(params.color_temperature, params.color_tint),
    //        params.exposure, params.shadows);
    //    //color_tint = user_cam_prof.color_temprature.tint();
    //    //Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();
    //    Eigen::Matrix3f T_RGB_cam = (m_processing_data.user_cam_prof.T_RGB_Cam).transpose();
    //    Eigen::Matrix3f T_FINAL_RGB = (m_processing_data.user_cam_prof.T_Final_RGB).transpose();
    //    m_processing_data.d_RGB_cam->write(T_RGB_cam.data(), napalm::SYNC_MODE_ASYNC);
    //    m_processing_data.d_Final_RGB->write(T_FINAL_RGB.data(), napalm::SYNC_MODE_ASYNC);
    //    //std::cout << T_RGB_cam << std::endl;
    //    m_ctx->finish(0);
    //    //linearization (black level and intensity normalization)
    //    //mapping gl shared objects
    //    //m_processing_data.d_raw_img_linearized->mapGLImage();
    //    for (int i = 0; i < 3; ++i)
    //        m_processing_data.d_rgba_img[i]->mapGLImage();
    //
    //
    //    (*m_hsv_correction)(
    //        m_processing_data.d_rgba_img_demosaiced.get(),
    //        m_processing_data.d_rgba_img[1].get(),
    //        m_processing_data.d_RGB_cam.get(),
    //        m_processing_data.d_T_Sensor_Preview.get(),
    //        m_processing_data.user_cam_prof.d_hue_sat_map_correction.get(),
    //        m_processing_data.user_cam_prof.white,
    //        m_processing_data.user_cam_prof.black,
    //        m_processing_data.user_cam_prof.black,
    //        m_processing_data.user_cam_prof.d_look_table.get(),
    //        0);
    //    (*m_tone_mapping)(
    //        m_processing_data.d_rgba_img[1].get(),
    //        m_processing_data.d_rgba_img[2].get(),
    //        m_processing_data.user_cam_prof.calc_exposure,
    //        m_processing_data.user_cam_prof.d_tone_mapping_table.get(),
    //        m_processing_data.d_Final_RGB.get()
    //        );
    //    m_ctx->finish(0);
    //
    //    //unmapping gl shared resources
    //    //m_processing_data.d_raw_img_linearized->unmapGLImage();
    //    for (int i = 0; i < 3; ++i)
    //        m_processing_data.d_rgba_img[i]->unmapGLImage();
    //    m_ctx->finish(0);
    //
    //    m_processing_data.latest = m_processing_data.d_rgba_img[2].get();
    //
    //}
}

void EditorWindow::parameterChanged(const cvl::ColorParameters & p)
{
    if (m_raw_img)
    {
        m_color_params = p;
        process(m_color_params, m_raw_img->camera_profiles[0]);
        printf("Open for processing");
        //int32_t tex_id = m_processing_data.d_rgba_img_demosaiced->getGLTextureID();
        int32_t tex_id = m_processing_data.latest->getGLTextureID();
        m_image_preview->setTextureToDraw(tex_id);
        m_image_preview->repaint();
    }
}

void EditorWindow::saveLayout()
{
    QString fileName
        = QFileDialog::getSaveFileName(this, tr("Save layout"));
    if (fileName.isEmpty())
        return;
    QFile file(fileName);
    if (!file.open(QFile::WriteOnly)) {
        QString msg = tr("Failed to open %1\n%2")
                        .arg(QDir::toNativeSeparators(fileName), file.errorString());
        QMessageBox::warning(this, tr("Error"), msg);
        return;
    }

    QByteArray geo_data = saveGeometry();
    QByteArray layout_data = saveState();

    bool ok = file.putChar((uchar)geo_data.size());
    if (ok)
        ok = file.write(geo_data) == geo_data.size();
    if (ok)
        ok = file.write(layout_data) == layout_data.size();

    if (!ok) {
        QString msg = tr("Error writing to %1\n%2")
                        .arg(QDir::toNativeSeparators(fileName), file.errorString());
        QMessageBox::warning(this, tr("Error"), msg);
        return;
    }
}

void EditorWindow::loadLayout()
{
    QString fileName
        = QFileDialog::getOpenFileName(this, tr("Load layout"));
    if (fileName.isEmpty())
        return;
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly)) {
        QString msg = tr("Failed to open %1\n%2")
                        .arg(QDir::toNativeSeparators(fileName), file.errorString());
        QMessageBox::warning(this, tr("Error"), msg);
        return;
    }

    uchar geo_size;
    QByteArray geo_data;
    QByteArray layout_data;

    bool ok = file.getChar((char*)&geo_size);
    if (ok) {
        geo_data = file.read(geo_size);
        ok = geo_data.size() == geo_size;
    }
    if (ok) {
        layout_data = file.readAll();
        ok = layout_data.size() > 0;
    }

    if (ok)
        ok = restoreGeometry(geo_data);
    if (ok)
        ok = restoreState(layout_data);

    if (!ok) {
        QString msg = tr("Error reading %1").arg(QDir::toNativeSeparators(fileName));
        QMessageBox::warning(this, tr("Error"), msg);
        return;
    }
}

static QAction *addCornerAction(const QString &text, QMainWindow *mw, QMenu *menu, QActionGroup *group,
                                Qt::Corner c, Qt::DockWidgetArea a)
{
    QAction *result = menu->addAction(text, mw, [=]() { mw->setCorner(c, a); });
    result->setCheckable(true);
    group->addAction(result);
    return result;
}

void EditorWindow::setupDockWidgets(const CustomSizeHintMap &customSizeHints)
{
    qRegisterMetaType<QDockWidget::DockWidgetFeatures>();

    QMenu *cornerMenu = m_dock_widget_menu->addMenu(tr("Top left corner"));
    QActionGroup *group = new QActionGroup(this);
    group->setExclusive(true);
    QAction *cornerAction = addCornerAction(tr("Top dock area"), this, cornerMenu, group, Qt::TopLeftCorner, Qt::TopDockWidgetArea);
    cornerAction->setChecked(true);
    addCornerAction(tr("Left dock area"), this, cornerMenu, group, Qt::TopLeftCorner, Qt::LeftDockWidgetArea);

    cornerMenu = m_dock_widget_menu->addMenu(tr("Top right corner"));
    group = new QActionGroup(this);
    group->setExclusive(true);
    cornerAction = addCornerAction(tr("Top dock area"), this, cornerMenu, group, Qt::TopRightCorner, Qt::TopDockWidgetArea);
    cornerAction->setChecked(true);
    addCornerAction(tr("Right dock area"), this, cornerMenu, group, Qt::TopRightCorner, Qt::RightDockWidgetArea);

    cornerMenu = m_dock_widget_menu->addMenu(tr("Bottom left corner"));
    group = new QActionGroup(this);
    group->setExclusive(true);
    cornerAction = addCornerAction(tr("Bottom dock area"), this, cornerMenu, group, Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
    cornerAction->setChecked(true);
    addCornerAction(tr("Left dock area"), this, cornerMenu, group, Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);

    cornerMenu = m_dock_widget_menu->addMenu(tr("Bottom right corner"));
    group = new QActionGroup(this);
    group->setExclusive(true);
    cornerAction = addCornerAction(tr("Bottom dock area"), this, cornerMenu, group, Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
    cornerAction->setChecked(true);
    addCornerAction(tr("Right dock area"), this, cornerMenu, group, Qt::BottomRightCorner, Qt::RightDockWidgetArea);

    m_dock_widget_menu->addSeparator();

    m_color_params_widget.reset(new
        ColorParametersWidget(this,
            Qt::WindowFlags(0)));
    addDockWidget(Qt::RightDockWidgetArea, &m_color_params_widget->getDockable());
}

void EditorWindow::initializeCompute()
{
    m_image_preview->makeCurrent();

    QOpenGLContext * mainGLContext = m_image_preview->context();
    
    napalm::GLSharedInfo window_data;
    QVariant nativeHandle = mainGLContext->nativeHandle();
#ifdef WIN32
    if (!nativeHandle.isNull() && nativeHandle.canConvert<QWGLNativeContext>())
    {
        QWGLNativeContext nativeContext = nativeHandle.value<QWGLNativeContext>();
        window_data.gl_context = (HGLRC)nativeContext.context();
        window_data.native_window = wglGetCurrentDC();
    }
#else
    if (!nativeHandle.isNull() && nativeHandle.canConvert<QGLXNativeContext>())
    {
        QGLXNativeContext nativeContext = nativeHandle.value<QGLXNativeContext>();
        window_data.gl_context = nativeContext.context();
        window_data.native_window = nativeContext.window();
    }
#endif


    auto * platforms_and_devices = napalm::getPlatformAndDeviceInfo("OpenCL");
    {
        napalm::PlatformAndDeviceInfo &other = *platforms_and_devices;
        for (int32_t i = 0; i < other.num_platforms; ++i)
        {
            std::cout << other.platforms[i] << std::endl;
            for (int32_t j = 0; j < other.num_devices[i]; ++j)
            {
                std::cout << "\t" << other.device_names[i][j] << std::endl;
            }
        }
        delete platforms_and_devices;
    }
    m_ctx = napalm::createContext("OpenCL", 2, 0, 5, &window_data);

    initAlgorithms();
}

void EditorWindow::switchLayoutDirection()
{
    if (layoutDirection() == Qt::LeftToRight)
        QApplication::setLayoutDirection(Qt::RightToLeft);
    else
        QApplication::setLayoutDirection(Qt::LeftToRight);
}