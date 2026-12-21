#include "window.h"
#ifdef WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#define GLFW_EXPOSE_NATIVE_WGL
#else
#define GLFW_EXPOSE_NATIVE_X11
#define GLFW_EXPOSE_NATIVE_GLX
#endif
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include <napalm/napalm.h>
#include <imgui.h>
// backends come from the vcpkg imgui port (glfw-binding, opengl3-binding features)
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <vector>
#include <stdexcept>
namespace pl
{
    Window::Window(int width, int height):
        m_width(width), m_height(height)
    {
        if (glfwInit() != GLFW_TRUE)
        {
            throw std::runtime_error("Cannot init glfw!");
        }
        const char* glsl_version = "#version 100";
#if HAVE_GLEW
        // GL 3.0 + GLSL 130
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
        //glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
        //glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#else
        glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#endif

        glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
        glfwWindowHint(GLFW_MAXIMIZED, GLFW_TRUE);

#if __APPLE__
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
        m_window = glfwCreateWindow(width, height, "PixelLight", 0, 0);
        if (!m_window)
        {
            glfwTerminate();
            throw std::runtime_error("Cannot create glfw window!");
        }
        glfwMakeContextCurrent(m_window);
        glfwSwapInterval(1); // Enable vsync

#if HAVE_GLEW
        // glewInit returns GLEW_OK (0) on success, not GL_TRUE
        if (glewInit() != GLEW_OK)
        {
            glfwDestroyWindow(m_window);
            m_window = nullptr;
            glfwTerminate();
            throw std::runtime_error("glew init failed");
        }
#endif
        glClearColor(0, 0, 0, 1);
        // Setup ImGui binding
           // Setup Dear ImGui binding
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO(); (void)io;
        
        //io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;  // Enable Keyboard Controls
        //io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;   // Enable Gamepad Controls
        ImGui_ImplGlfw_InitForOpenGL(m_window, true);
        ImGui_ImplOpenGL3_Init(glsl_version);
        //io.NavFlags |= ImGuiNavFlags_EnableKeyboard;  // Enable Keyboard Controls
        //io.NavFlags |= ImGuiNavFlags_EnableGamepad;   // Enable Gamepad Controls

        // Setup style
        ImGui::StyleColorsDark();

        printf("OpenGL vendor string: %s \n", glGetString(GL_VENDOR));
        printf("OpenGL device string: %s \n", glGetString(GL_RENDERER));
        printf("OpenGL version string: %s \n", glGetString(GL_VERSION));
        printf("OpenGL shading version string: %s \n", glGetString(GL_SHADING_LANGUAGE_VERSION));
        
        while (glGetError() != 0)
            glGetError();
    }
    void Window::swapBuffers()
    {
        glfwSwapBuffers(m_window);
    }
    bool Window::beginRender(const std::map<EventId, bool> & enabled_events,
                             std::vector<Event> & events)
    {
        if (glfwWindowShouldClose(m_window))
            return false;
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        if (ImGui::BeginMainMenuBar())
        {
            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::MenuItem("New", "CTRL+N")) {}
                auto it = enabled_events.find(EVENT_ID_OPEN_IMG);
                if (ImGui::MenuItem("Open..", "CTRL+O", false, it != enabled_events.end() && it->second))
                { 
                    events.push_back(Event(EVENT_ID_OPEN_IMG)); 
                }
                if (ImGui::MenuItem("Save", "CTRL+S")) { events.push_back(Event(EVENT_ID_SAVE_IMG)); }
                if (ImGui::MenuItem("Save Preview image")) { events.push_back(Event(EVENT_ID_SAVE_PREVIEW_IMG)); }
                if (ImGui::MenuItem("Save As..")) {}
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Edit"))
            {
                auto it = enabled_events.find(EVENT_ID_UNDO);
                if (ImGui::MenuItem("Undo", "CTRL+Z", false, it != enabled_events.end() && it->second)) 
                { 
                    events.push_back(Event(EVENT_ID_UNDO)); 
                }

                it = enabled_events.find(EVENT_ID_REDO);
                if (ImGui::MenuItem("Redo", "CTRL+Y", false, it != enabled_events.end() && it->second))
                { 
                    events.push_back(Event(EVENT_ID_REDO)); 
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Cut", "CTRL+X", false, false)) {} // Disabled item
                if (ImGui::MenuItem("Copy", "CTRL+C")) {}
                if (ImGui::MenuItem("Paste", "CTRL+V")) {}
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }
        // the glfw backend feeds keys to ImGui; use ImGuiKey_* names (not raw GLFW codes)
        const bool ctrl = ImGui::GetIO().KeyCtrl;
        const bool text_input = ImGui::GetIO().WantTextInput;
        auto it = enabled_events.find(EVENT_ID_UNDO);
        if (ctrl && !text_input && ImGui::IsKeyPressed(ImGuiKey_Z) &&
            it != enabled_events.end() && it->second) //  UNDO
        {
            events.push_back(Event(EVENT_ID_UNDO));
        }
        it = enabled_events.find(EVENT_ID_REDO);
        if (ctrl && !text_input && ImGui::IsKeyPressed(ImGuiKey_Y) &&
            it != enabled_events.end() && it->second) //  REDO
        {
            events.push_back(Event(EVENT_ID_REDO));
        }
        it = enabled_events.find(EVENT_ID_OPEN_IMG);
        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_O) &&
            it != enabled_events.end() && it->second) //  OPEN
        {
            events.push_back(Event(EVENT_ID_OPEN_IMG));
        }
        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S)) //save image
        {
            events.push_back(Event(EVENT_ID_SAVE_IMG));
        }

        return true;
    }
    void Window::render()
    {
        // Rendering
        glfwGetFramebufferSize(m_window, &m_width, &m_height);
        glViewport(0, 0, m_width, m_height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(m_window);
    }
    void Window::getWindowData(napalm::GLSharedInfo & window_data)
    {
#ifdef WIN32
        window_data.gl_context = glfwGetWGLContext(m_window);
        window_data.native_window = GetDC(glfwGetWin32Window(m_window));
#else
        window_data.gl_context = glfwGetGLXContext(m_window);
        window_data.native_window = glfwGetX11Display();
#endif
    }
    Window::~Window()
    {
        if (m_window)
        {
            ImGui_ImplOpenGL3_Shutdown();
            ImGui_ImplGlfw_Shutdown();
            ImGui::DestroyContext();
            glfwDestroyWindow(m_window);
            m_window = nullptr;
        }
        glfwTerminate();
    }
}
