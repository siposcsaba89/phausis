
#include "editor_window.h"
#include "widgets/dockable_widget.h"
#include "ui_coloreditor_widget.h"
#include <CVLight/img_io.h>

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
    connect(m_color_params_widget.get(), &ColorParametersWidget::colorParamsWidgetReleased,
        this, &EditorWindow::colorParametersReleased);



    //TODO set latest dir
    //m_ui.file_browser.setCurrentDirectory(
    //    m_app_cfg_data.user_directories.open_directory
    //);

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


    menu->addAction(tr("Save as jpg"), this, &EditorWindow::saveJPG, Qt::CTRL + Qt::Key_S);
    menu->addAction(tr("Save preview as jpg"), this, &EditorWindow::savePreviewAsJPG);
    menu->addSeparator();
    menu->addAction(tr("Save layout..."), this, &EditorWindow::saveLayout);
    menu->addAction(tr("Load layout..."), this, &EditorWindow::loadLayout);
    menu->addAction(tr("Switch layout direction"),this, &EditorWindow::switchLayoutDirection);

    menu->addSeparator();
    menu->addAction(tr("&Quit"), this, &QWidget::close);


    {
        QMenu* menu = menuBar()->addMenu(tr("&Edit"));

        menu->addAction(tr("Undo..."), this, &EditorWindow::undo, Qt::CTRL + Qt::Key_Z);
        menu->addAction(tr("Redo..."), this, &EditorWindow::redo, Qt::CTRL + Qt::Key_Y);
    }
    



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
    m_raw_loader = raw_loader;
    // create memory for current img pipeline
    initProcess(raw_loader);

    m_preview_data.need_processing = true;
    //TODO update app config data
    //m_app_cfg_data.user_directories.opened_files.push_back(
    //    m_ui.file_browser.getSelectedFilePath());
}

void EditorWindow::initProcess(rl::RawFileLoader * loader)
{
    //loads raw file into memory, selected by user
    loader->open(m_ctx);
    const auto& raw_img = loader->getRawImage();

    // get camera profiles, todo: make it selectable by the user
    auto& prof = raw_img.camera_profiles[0];
    m_d_raw_camera_data.cam_prof = prof;
    if (raw_img.has_cam_neutral)
    {
        m_user_cam_prof.color_params.color_temprature = cvl::cameraNeutralToXy(raw_img.camera_neutral,
            prof.T_ColorMatrices[0],
            prof.T_ColorMatrices[1],
            prof.calibration_temperatures[0],
            prof.calibration_temperatures[1]);
    }
    {
        m_user_cam_prof.color_params.gain = raw_img.stage3_gain;
        m_user_cam_prof.color_params.shadow_scale = raw_img.shadow_scale;

        /// memory allocation for the pipeline
        auto& d_raw_img = m_d_raw_camera_data.raw_img.d_img;
        auto new_img_size = napalm::ImgRegion(raw_img.bounds.w, raw_img.bounds.h);
        auto new_img_format = napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
            raw_img.mosaic_info.data_format);
        if (!d_raw_img || d_raw_img->img_size != new_img_size ||
            d_raw_img->format != new_img_format)
        {
            m_d_raw_camera_data.raw_img.d_img.reset(m_ctx->createImg(
                new_img_format,
                new_img_size,
                napalm::MEM_FLAG_READ_WRITE));

        }
        ///upload rdata
        m_d_raw_camera_data.raw_img.d_img->write(raw_img.img_data, napalm::SYNC_MODE_ASYNC);
    }

    /// TODO preview size
    Eigen::Vector2i prev_size = m_image_preview->getPreviewSize(
        Eigen::Vector2i(raw_img.linearization_info.active_area.w,
            raw_img.linearization_info.active_area.h));

    {
        //hsv parameters       
        Eigen::Matrix3f T_Sensor_Preview = m_image_preview->T_Sensor_Preview(
            Eigen::Vector2i(raw_img.linearization_info.active_area.w,
                raw_img.linearization_info.active_area.h)
        ).transpose(); /// because column order

        m_hsv_correction->getParams().initRawMatrices(*m_ctx, T_Sensor_Preview.inverse(), prof);
    }

    /// debayer parameters
    {
        m_debayer->getParams().init(*m_ctx, raw_img.linearization_info, raw_img.mosaic_info);
        m_tone_mapping->getParams().init(*m_ctx);
    } /// end debayer parameters

    /// setting input and output for every module
    {
        m_debayer->setInOut(&m_d_raw_camera_data.raw_img,
            &m_d_raw_camera_data.rgba_img_demosaiced);
        m_hsv_correction->setInOut(&m_d_raw_camera_data.rgba_img_demosaiced,
            &m_preview_data.rgba_img[0]);
        m_tone_mapping->setInOut(&m_preview_data.rgba_img[0],
            &m_preview_data.rgba_img[1]);
        m_histogram->setInOut(&m_preview_data.rgba_img[1], nullptr);
    }

    m_d_raw_camera_data.d_raw_img_linearized.reset(m_ctx->createImg(
        napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
            raw_img.mosaic_info.data_format),
        napalm::ImgRegion(raw_img.linearization_info.active_area.w,
            raw_img.linearization_info.active_area.h),
        napalm::MEM_FLAG_READ_WRITE));
    m_debayer->setLinearizedImage(m_d_raw_camera_data.d_raw_img_linearized.get());

    m_d_raw_camera_data.rgba_img_demosaiced.d_img.reset(m_ctx->createImg(
        napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
            raw_img.mosaic_info.data_format),
        napalm::ImgRegion(raw_img.linearization_info.active_area.w,
            raw_img.linearization_info.active_area.h),
        napalm::MEM_FLAG_READ_WRITE));

    for (int i = 0; i < 2; ++i)
    {
        m_preview_data.rgba_img[i].d_img.reset(m_ctx->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
                raw_img.mosaic_info.data_format),
            napalm::ImgRegion(prev_size.x(),
                prev_size.y()),
            napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));
    }

    /// finish operations
    m_ctx->finish(0);

    ///not needed to be gl shared image, fix it later
    m_debayer->execute();
}

void EditorWindow::initCommands()
{
    // command pipe initialization
    {
        m_debayer.reset(new pl::cmd::Debayer(*m_ctx));
        m_hsv_correction.reset(new pl::cmd::HSVCorrection(*m_ctx));
        m_tone_mapping.reset(new pl::cmd::ToneMapping(*m_ctx));
        m_histogram.reset(new pl::cmd::Histogram(*m_ctx));
        m_command_pipe.reset(new au::CommandPipe());
        m_command_pipe->m_command_pipe.push_back(m_debayer.get());
        m_command_pipe->m_command_pipe.push_back(m_hsv_correction.get());
        m_command_pipe->m_command_pipe.push_back(m_tone_mapping.get());
        m_command_pipe->m_command_pipe.push_back(m_histogram.get());
    }

}

void EditorWindow::process(const cvl::UserCameraProfile& usr_cam_prof,
    const cvl::CameraProfile& cam_prof)
{
    //hue sat map update
    m_hsv_correction->getParams().update(*m_ctx, cam_prof, usr_cam_prof);
    //tone mapping param set
    m_tone_mapping->getParams().update(*m_ctx, usr_cam_prof);

    // processing command queue
    for (int i = 0; i < 2; ++i)
        m_preview_data.rgba_img[i].d_img->mapGLImage();
    m_ctx->finish(0);

    m_hsv_correction->execute();
    m_ctx->finish(0);
    m_tone_mapping->execute();
    m_ctx->finish(0);
    m_histogram->execute();
    m_ctx->finish(0);

    //unmapping gl shared resources
    for (int i = 0; i < 2; ++i)
        m_preview_data.rgba_img[i].d_img->unmapGLImage();
    m_preview_data.latest = m_preview_data.rgba_img[1].d_img.get();
}

void EditorWindow::parameterChanged(const cvl::ColorParameters & p)
{
    if (m_raw_loader)
    {
        m_user_cam_prof.color_params.shadows = p.shadows;
        m_user_cam_prof.color_params.exposure = p.exposure;
        m_user_cam_prof.color_params.tone_control_points = p.tone_control_points;
        m_user_cam_prof.color_params.color_temprature = p.color_temprature;
        //m_user_cam_prof.color_params.lut_curve_type = p.lut_curve_type;
        //m_user_cam_prof.color_params.gain = p.gain;

        std::cout << m_user_cam_prof.color_params.exposure << std::endl;
        std::cout << m_user_cam_prof.color_params.shadows << std::endl;
        std::cout << m_user_cam_prof.color_params.tone_control_points.size() << std::endl;
        
        for (auto& cp : m_user_cam_prof.color_params.tone_control_points)
        {
            std::cout << cp.transpose() << std::endl;
        }


        m_user_cam_prof.updateCameraProfile(m_d_raw_camera_data.cam_prof,
            *m_ctx);
        process(m_user_cam_prof, m_d_raw_camera_data.cam_prof);
        m_ctx->finish(0);

        //update image
        {
            auto tex_id = m_preview_data.latest->getGLTextureID();
            //auto tex_id = m_preview_data.d_rgba_img_demosaiced->getGLTextureID();
            m_image_preview->setTextureToDraw(tex_id);
            m_image_preview->repaint();
        }
    }
}

void EditorWindow::colorParametersReleased()
{
    // drop edits until the last one
    if (m_event_queue.size() > 0)
        m_event_queue.resize(m_event_idx + 1);
    m_event_queue.push_back(
        {
            pl::Event(pl::EVENT_ID_COLOR_PARAMETERS_CHANGED),
            m_user_cam_prof.color_params
        });
    m_event_idx = m_event_queue.size() - 1;
}

void EditorWindow::undo()
{
    if (m_event_idx > 0)
    {
        --m_event_idx;
        m_preview_data.need_processing = true;
        m_color_params_widget->setParameters(m_event_queue[m_event_idx].second);
        parameterChanged(m_event_queue[m_event_idx].second);
    }
}

void EditorWindow::redo()
{
    if (m_event_queue.size() > 0 && m_event_idx < m_event_queue.size() - 1)
    {
        ++m_event_idx;
        m_preview_data.need_processing = true;
        m_color_params_widget->setParameters(m_event_queue[m_event_idx].second);
        parameterChanged(m_event_queue[m_event_idx].second);
    }
}

void EditorWindow::saveJPG()
{
    QString file_name = QFileDialog::getSaveFileName(this,
        tr("Save preview"), QString(), tr("Image Files (*.jpg)"));
    if (file_name.isEmpty())
        return;
    std::string path = file_name.toStdString();
    
    std::unique_ptr<cvl::ImgWriter> img_writer_jpg = cvl::ImgWriter::create(*m_ctx);
    ///allocate memory
    auto& img = m_d_raw_camera_data.rgba_img_demosaiced.d_img;
    //todo : do it with the size given by the user
    napalm::ImgRegion img_size = img->img_size;
    napalm::ImgFormat img_format = img->format;

    m_processing_data.allocate(*m_ctx, img_size, img_format);

    Eigen::Matrix3f T_Orig_ImgDest = Eigen::Matrix3f::Identity();

    //update image space transformation matrices
    T_Orig_ImgDest(0) = img->img_size.x / (float)img_size.x;
    T_Orig_ImgDest(4) = img->img_size.y / (float)img_size.y;
    T_Orig_ImgDest = T_Orig_ImgDest.transpose().eval(); // column wise
    m_hsv_correction->getParams().initRawMatrices(*m_ctx, T_Orig_ImgDest.inverse(),
        m_d_raw_camera_data.cam_prof);

    // update input output
    {
        m_hsv_correction->setInOut(&m_d_raw_camera_data.rgba_img_demosaiced,
            &m_processing_data.rgba_img[0]);
        m_tone_mapping->setInOut(&m_processing_data.rgba_img[0],
            &m_processing_data.rgba_img[1]);
    }
    //execute 
    m_hsv_correction->execute();
    m_tone_mapping->execute();
    img_writer_jpg->write(path,
        *m_processing_data.rgba_img[1].d_img);

    // update input output
    //reset input output data
    {
        const auto& raw_img = m_raw_loader->getRawImage();

        //hsv parameters       
        Eigen::Matrix3f T_Sensor_Preview =
            m_image_preview->T_Sensor_Preview(
                Eigen::Vector2i(raw_img.linearization_info.active_area.w,
                    raw_img.linearization_info.active_area.h)).transpose(); /// because column order
        m_hsv_correction->getParams().initRawMatrices(
            *m_ctx, T_Sensor_Preview.inverse(),
            m_d_raw_camera_data.cam_prof);

        m_hsv_correction->setInOut(&m_d_raw_camera_data.rgba_img_demosaiced,
            &m_preview_data.rgba_img[0]);
        m_tone_mapping->setInOut(&m_preview_data.rgba_img[0],
            &m_preview_data.rgba_img[1]);
    }
}

void EditorWindow::savePreviewAsJPG()
{
    QString file_name = QFileDialog::getSaveFileName(this,
        tr("Save preview"), QString(), tr("Image Files (*.jpg)"));
    if (file_name.isEmpty())
        return;
    std::string path = file_name.toStdString();
    std::unique_ptr<cvl::ImgWriter> img_writer_jpg = cvl::ImgWriter::create(*m_ctx);
    img_writer_jpg->write(path, *m_preview_data.latest);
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

    initCommands();
}

void EditorWindow::switchLayoutDirection()
{
    if (layoutDirection() == Qt::LeftToRight)
        QApplication::setLayoutDirection(Qt::RightToLeft);
    else
        QApplication::setLayoutDirection(Qt::LeftToRight);
}