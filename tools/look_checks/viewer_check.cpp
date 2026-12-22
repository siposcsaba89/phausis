#include <map>
#include <thread>
#include <sstream>
#include <iostream>
#include <regex>
#define private public
#include "pixel_light.h"
#define main viewer_main
#include "pixel_light.cpp"
#undef main
static void shot(const char * f){ int w[4]; glGetIntegerv(GL_VIEWPORT,w); std::vector<uint8_t> d(w[2]*w[3]*3); glPixelStorei(GL_PACK_ALIGNMENT,1); glReadPixels(0,0,w[2],w[3],GL_RGB,GL_UNSIGNED_BYTE,d.data()); cv::Mat m(w[3],w[2],CV_8UC3,d.data()); cv::flip(m,m,0); cv::cvtColor(m,m,cv::COLOR_RGB2BGR); cv::imwrite(f,m); }
int main(int c, char ** v)
{
    pl::PixelLight p(1,(const char**)v);
    std::map<pl::EventId,bool> en; std::vector<pl::Event> ev,e2;
    for (int a=1;a<c;++a){
        for(int f=0;f<3;++f){ p.m_window->beginRender(en,ev); ImGui::SetNextWindowPos({420,30}); ImGui::SetNextWindowSize({1150,790}); ImGui::Begin("Demosaiced"); ImGui::End(); p.m_window->render(); }
        p.m_window->beginRender(en,ev);
        auto l=std::make_shared<rl::RawFileLoader>(); l->parse(v[a]);
        bool ok=p.createUpdateCommandPipe(l); p.m_window->render();
        if(!ok){ printf("open failed %s\n",v[a]); fflush(stdout); continue; }
        auto & d=p.m_d_raw_camera_data;
        for(size_t k=0;k<d.available_profiles.size();++k){
            if(k){ Eigen::Vector3f w=p.m_user_cam_prof.camera_white; p.selectProfile(k); p.updatePreviewMatrices(); p.m_user_cam_prof.updateCameraProfile(d.cam_prof,*p.m_ctx,w); }
            else p.m_user_cam_prof.updateCameraProfile(d.cam_prof,*p.m_ctx);
            p.process(p.m_user_cam_prof,d.cam_prof);
            for(int f=0;f<4;++f){ p.m_window->beginRender(en,ev);
                if(!f) ImGui::SetNextWindowSize({380,520}); ImGui::SetNextWindowPos({10,30}); ImGui::Begin("Tone",0); ImGui::SetWindowSize({380,620}); ImGui::End();
                ImGui::SetNextWindowPos({10,700}); ImGui::SetNextWindowSize({380,80}); ImGui::Begin("Profile"); ImGui::End();
                p.m_ui.preview_window.updateUI(p.m_preview_data.latest->getGLTextureID());
                auto h=p.m_histogram->getHistogram(); uint32_t * q=(uint32_t*)h->map(); p.m_ui.color_settings.update(p.m_user_cam_prof.color_params,p.m_tone_mapping->getParams().tone_table,e2,q); h->unmap(); p.updateProfileSelector();
                p.m_window->render(); }
            glReadBuffer(GL_FRONT); shot(("v"+std::to_string(a)+"_"+std::to_string(k)+".png").c_str());
            printf("%s: %s  %.0f K tint %.1f\n",v[a],d.cam_prof.name.c_str(),p.m_user_cam_prof.color_params.color_temprature.temperature(),p.m_user_cam_prof.color_params.color_temprature.tint()); fflush(stdout);
        } }
    fflush(stdout); std::_Exit(0);
}
