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

#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include "widgets/color_params_widget.h"
#include <memory>
#include <raw_light/raw_light.h>
#include <commands/operands.h>
#include <commands/debayer.h>
#include <commands/hsv_correction.h>
#include <commands/tone_mapping.h>
#include <commands/cmd_histogram.h>
#include <app_utils/app_utils.h>
#include <app_utils/command_queue.hpp>


namespace pl
{

enum EventId : int32_t
{
    EVENT_ID_INVALID = -1,
    EVENT_ID_COLOR_PARAMETERS_CHANGED = 0,
    EVENT_ID_TONE_CURVE_CHANGED = 1,

    EVENT_ID_UNDO = 1000,
    EVENT_ID_REDO = 1001,
    EVENT_ID_SAVE_PREVIEW_IMG = 1002,
    EVENT_ID_SAVE_IMG = 1003,
    EVENT_ID_OPEN_IMG = 1004
};

static const std::map<EventId, std::string> s_events_map =
{
    { EVENT_ID_INVALID , "Invalid Event"},
    { EVENT_ID_COLOR_PARAMETERS_CHANGED, "Color parameter chaged"},
    { EVENT_ID_TONE_CURVE_CHANGED, "Tone curve changed"},
};

struct Event
{
    Event(EventId id = EVENT_ID_INVALID) : event_id(id) {}
    EventId event_id = EVENT_ID_INVALID;
};

}


class PreviewWidget;
class ToolBar;
QT_FORWARD_DECLARE_CLASS(QMenu)

class EditorWindow : public QMainWindow
{
    Q_OBJECT

public:
    typedef QMap<QString, QSize> CustomSizeHintMap;

    explicit EditorWindow(const CustomSizeHintMap &customSizeHints,
                        QWidget *parent = Q_NULLPTR,
                        Qt::WindowFlags flags = 0);

public:
    void actionTriggered(QAction *action);
    void saveLayout();
    void loadLayout();
    void switchLayoutDirection();
    void setDockOptions();
    void openForProcessing(rl::RawFileLoader * raw_loader);
    ///processing related
    void initProcess(rl::RawFileLoader * loader);
    void initAlgorithms();
    void process(const cvl::ColorParameters & params,
        const cvl::CameraProfile & cam_prof);
    void parameterChanged(const cvl::ColorParameters & p);
private:
    void setupToolBar();
    void setupMenuBar();
    void setupDockWidgets(const CustomSizeHintMap &customSizeHints);
    void initializeCompute();
    //QList<ToolBar*> toolBars;
    PreviewWidget* m_image_preview = nullptr;
    QMenu *m_dock_widget_menu = nullptr;
    QMenu *m_main_window_menu = nullptr;
    std::unique_ptr<ColorParametersWidget> m_color_params_widget;

    struct RawCameraData
    {
        cvl::CameraProfile cam_prof;
        pl::cmd::ImgOperand raw_img;
        std::unique_ptr<napalm::Img> d_raw_img_linearized;
        pl::cmd::ImgOperand rgba_img_demosaiced;
    } m_d_raw_camera_data;

    struct PrewiewData
    {
        bool need_processing = true;
        napalm::Img* latest = nullptr;
        pl::cmd::ImgOperand rgba_img[2];
    } m_preview_data;

    //
    struct ProcessingData
    {
        void allocate(napalm::Context& ctx, const napalm::ImgRegion& img_size,
            const napalm::ImgFormat& format)
        {
            //todo  - only if the memory is greather than the current allocated size
            if (!rgba_img[0].d_img || rgba_img[0].d_img->img_size < img_size || rgba_img[0].d_img->format != format)
            {
                rgba_img[0].d_img.reset(ctx.createImg(format, img_size,
                    napalm::MEM_FLAG_READ_WRITE |
                    napalm::MEM_FLAG_ALLOC_HOST_PTR));
                rgba_img[1].d_img.reset(ctx.createImg(format, img_size,
                    napalm::MEM_FLAG_READ_WRITE |
                    napalm::MEM_FLAG_ALLOC_HOST_PTR));
            }
        }
        pl::cmd::ImgOperand rgba_img[2];
    } m_processing_data;

    //compute context stuff
    napalm::Context * m_ctx = nullptr;

    /// Application config type
    au::ApplicationConfig m_app_cfg;
    au::AppCfgData m_app_cfg_data;

    //data for processing
    cvl::TableF m_tone_table;
    cvl::ColorParameters m_color_params;


    /// Command pipeline
    std::unique_ptr<au::CommandPipe> m_command_pipe;

    /// commands
    std::unique_ptr<pl::cmd::Debayer> m_debayer;
    std::unique_ptr<pl::cmd::HSVCorrection> m_hsv_correction;
    std::unique_ptr<pl::cmd::ToneMapping> m_tone_mapping;
    std::unique_ptr<pl::cmd::Histogram> m_histogram;

    //camera profile user settings
    cvl::UserCameraProfile m_user_cam_prof;

    //undo redo functionality
    std::vector<std::pair<pl::Event, cvl::ColorParameters>> m_event_queue;
    size_t m_event_idx = 0;

};

#endif // MAINWINDOW_H
