#include "tone_curve.h"
#include "gui_utils.h"


std::vector<float> split_spline(const std::vector<Eigen::Vector2f> & data)
{
    // This code computes the unique curve such that:
    //		It is C0, C1, and C2 continuous
    //		The second derivative is zero at the end points

    int count = (int)data.size();

    assert(count >= 2 && "Too few points");

    int start = 0;
    int end = count;

    float A = data[start + 1].x() - data[start].x();
    float B = (data[start + 1].y() - data[start].y()) / A;

    std::vector<float> S;
    S.resize(count);

    S[start] = B;

    int j;

    // Slopes here are a weighted average of the slopes
    // to each of the adjcent control points.

    for (j = start + 2; j < end; ++j)
    {

        float C = data[j].x() - data[j - 1].x();
        float D = (data[j].y() - data[j - 1].y()) / C;

        S[j - 1] = (B * C + D * A) / (A + C);

        A = C;
        B = D;

    }

    S[end - 1] = 2.0f * B - S[end - 2];
    S[start] = 2.0f * S[start] - S[start + 1];

    if ((end - start) > 2)
    {

        std::vector<float> E;
        std::vector<float> F;
        std::vector<float> G;

        E.resize(count);
        F.resize(count);
        G.resize(count);

        F[start] = 0.5f;
        E[end - 1] = 0.5f;
        G[start] = 0.75f * (S[start] + S[start + 1]);
        G[end - 1] = 0.75f * (S[end - 2] + S[end - 1]);

        for (j = start + 1; j < end - 1; ++j)
        {

            A = (data[j + 1].x() - data[j - 1].x()) * 2.0f;

            E[j] = (data[j + 1].x() - data[j].x()) / A;
            F[j] = (data[j].x() - data[j - 1].x()) / A;
            G[j] = 1.5f * S[j];

        }

        for (j = start + 1; j < end; ++j)
        {

            A = 1.0f - F[j - 1] * E[j];

            if (j != end - 1) F[j] /= A;

            G[j] = (G[j] - G[j - 1] * E[j]) / A;

        }

        for (j = end - 2; j >= start; --j)
            G[j] = G[j] - F[j] * G[j + 1];

        for (j = start; j < end; ++j)
            S[j] = G[j];

    }
    return S;
}

inline float EvaluateSplineSegment(
    float x,
    float x0,
    float y0,
    float s0,
    float x1,
    float y1,
    float s1)
{

    float A = x1 - x0;

    float B = (x - x0) / A;

    float C = (x1 - x) / A;

    float D = ((y0 * (2.0f - C + B) + (s0 * A * B)) * (C * C)) +
        ((y1 * (2.0f - B + C) - (s1 * A * C)) * (B * B));

    return D;

}

float eval_spline_segment(const std::vector<float> & S,
    const std::vector<Eigen::Vector2f> & data,
    float x)
{
    int count = (int)S.size();

    // Check for off each end of point list.

    if (x <= data[0].x())
        return data[0].y();

    if (x >= data[count - 1].x())
        return data[count - 1].y();

    // Binary search for the index.

    int lower = 1;
    int upper = count - 1;

    while (upper > lower)
    {

        int mid = (lower + upper) >> 1;

        if (x == data[mid].x())
        {
            return data[mid].y();
        }

        if (x > data[mid].x())
            lower = mid + 1;
        else
            upper = mid;

    }

    assert(upper == lower && "Binary search error in point list");

    int j = lower;

    // X [j - 1] < x <= X [j]
    // A is the distance between the X [j] and X [j - 1]
    // B and C describe the fractional distance to either side. B + C = 1.

    // We compute a cubic spline between the two points with slopes
    // S[j-1] and S[j] at either end. Specifically, we compute the 1-D Bezier
    // with control values:
    //
    //		Y[j-1], Y[j-1] + S[j-1]*A, Y[j]-S[j]*A, Y[j]

    return EvaluateSplineSegment(x,
        data[j - 1].x(),
        data[j - 1].y(),
        S[j - 1],
        data[j].x(),
        data[j].y(),
        S[j]);
}

namespace cvl
{
namespace gui
{

ToneSettings::ToneSettings()
{
}

bool ToneSettings::update(ToneSettingsData & data)
{
    m_had_action = false;
    ImGui::Begin("Tone");
    ImVec2 minr = ImGui::GetWindowContentRegionMin();

    {
        ImVec2 maxr = ImGui::GetWindowContentRegionMax();
        ImGui::BeginChild("Curv", ImVec2(maxr.x - minr.x, maxr.x - minr.x), true,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
        );
        Eigen::Vector2f win_pos = imvec2eigen(ImGui::GetWindowPos());

        Eigen::Vector2f win_size = imvec2eigen(ImGui::GetWindowSize());

        
        //static bool moving_point_active = false;
        if (ImGui::IsMouseHoveringWindow() && ImGui::IsMouseClicked(0))
        {
            auto mp = ImGui::GetMousePos();
            auto pos = imvec2eigen(ImVec2((mp.x - win_pos.x()) / win_size.x(), 1.0f - ((mp.y - win_pos.y()) / win_size.y())));

            for (size_t i =0; i < m_control_points.size();++i)
            {
                if ((m_control_points[i] - pos).norm() < 0.05)
                {
                    m_current_selected = int(i);
                    break;
                }
            }
            if (m_current_selected  < 0)
            {
                m_control_points.push_back(pos);
                m_current_selected = int(m_control_points.size() - 1);
                m_had_action = true;
            }
        }
        if (ImGui::IsMouseHoveringWindow() && ImGui::IsMouseDown(0) &&
            m_current_selected  > 0 )
        {

            Eigen::Vector2f delta = imvec2eigen(ImGui::GetIO().MouseDelta).cwiseProduct(win_size.cwiseInverse());
            delta.y() *= -1;
            m_control_points[m_current_selected] += delta;
            m_had_action = true;
        }
        if (!ImGui::IsMouseDown(0))
        {
            auto mp = ImGui::GetMousePos();
            if (m_current_selected > 0 &&
                (mp.x > win_pos.x() + win_size.x() ||
                    mp.y > win_pos.y() + win_size.y() ||
                    mp.x < win_pos.x() || mp.y < win_pos.y()))
            {
                std::vector<Eigen::Vector2f> tmp(m_control_points.size() - 1);
                for (int j = 0, i = 0; j < int(m_control_points.size()); ++j)
                {
                    if (j != m_current_selected)
                    {
                        tmp[i] = m_control_points[j];
                        ++i;
                    }
                }
                std::swap(tmp, m_control_points);
                m_had_action = true;
            }            
            m_current_selected = -1;
        }
        if (ImGui::IsMouseHoveringWindow() && ImGui::IsMouseClicked(1))
        {
            auto mp = ImGui::GetMousePos();
            auto pos = imvec2eigen(ImVec2((mp.x - win_pos.x()) / win_size.x(), 1.0f - ((mp.y - win_pos.y()) / win_size.y())));

            for (auto it = m_control_points.begin(); it != m_control_points.end();++it)
            {
                if ((*it - pos).norm() < 0.05)
                {
                    m_had_action = true;
                    m_control_points.erase(it);
                    break;
                }
            }
        }


        auto dl = ImGui::GetWindowDrawList();
        for (auto & p : m_control_points)
        {
            //std::cout << "pos : " << p.x() << "  " << p.y() << std::endl;
            dl->AddCircleFilled(eigen2imvec(
                (Eigen::Vector2f(p.x(), 1 - p.y())).cwiseProduct(win_size) + win_pos
            ), 5, ImColor(255, 255, 255));
        }

        {

            if (m_had_action)
            {
                auto tmp = m_control_points;
                std::sort(tmp.begin(), tmp.end(), [](const Eigen::Vector2f & v1,
                    const Eigen::Vector2f & v2) -> bool {return v1.x() < v2.x(); });
                std::vector<float> poly = split_spline(tmp);
            
            
                data.tone_table.height = 1;
                data.tone_table.width = 1025;
                data.tone_table.table_data.resize(data.tone_table.width);
                for (size_t i = 0; i < 1025; ++i)
                {
                    float v = i / 1024.0f;
                    data.tone_table.table_data[i] = eval_spline_segment(poly, tmp, v);
            
                }
                //user_cam_prof.updateToneTable(*m_ctx, tone_table);
            }
            m_im_line.resize(data.tone_table.width);
            for (size_t i = 0; i < 1025; ++i)
            {
                float v = i / 1025.0f;
                m_im_line[i] = eigen2imvec((Eigen::Vector2f(v, 1 - data.tone_table.table_data[i])).cwiseProduct(win_size) + win_pos);
            }
            dl->AddPolyline(m_im_line.data(), int(m_im_line.size()), IM_COL32(255, 0, 0, 255), false, 1);

        }
        ImGui::EndChild();
    }
    //ImGui::Text("ASDLMASDASDASDASDAS DAS");
    ImGui::End();
    return m_had_action;
}

ToneSettings::~ToneSettings()
{
}


}
}
