#include "platform/window.hpp"

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>
#include <imgui_impl_glfw.h>

#include <stdexcept>

namespace platform {

Window::Window(const WindowConfig& config) {
    glfwInit();

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, config.resizable ? GLFW_TRUE : GLFW_FALSE);

    window_ = glfwCreateWindow(static_cast<int>(config.width),
                               static_cast<int>(config.height),
                               config.title, nullptr, nullptr);
    if (!window_) {
        throw std::runtime_error("failed to create GLFW window");
    }
    title_ = config.title;

    registerCallBack(window_);
}

Window::~Window() {
    if (window_) {
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }
    glfwTerminate();
}

void Window::registerCallBack(GLFWwindow *window) {
    glfwSetWindowUserPointer(window, this);
    glfwSetFramebufferSizeCallback(window, framebufferResizeCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetKeyCallback(window, KeyCallback);
    glfwSetMouseButtonCallback(window, mouseButtonCallback);
    glfwSetWindowFocusCallback(window, windowFocusCallback);
}

void Window::pollEvents() {
    glfwPollEvents();
}

float Window::contentScale() const {
    float x = 1.0f;
    glfwGetWindowContentScale(window_, &x, nullptr);
    return x;
}

void Window::initImGuiPlatform() {
    if (!ImGui_ImplGlfw_InitForVulkan(window_, true))
        throw std::runtime_error("failed to initialize ImGui window backend");
}

void Window::beginImGuiFrame() {
    ImGui_ImplGlfw_NewFrame();
}

void Window::shutdownImGuiPlatform() {
    ImGui_ImplGlfw_Shutdown();
}

void Window::waitEvents() {
    glfwWaitEvents();
}

bool Window::shouldClose() const {
    return glfwWindowShouldClose(window_) != 0;
}

void Window::setCursorMode(CursorMode mode) {
    int glfwMode = GLFW_CURSOR_NORMAL;
    switch (mode) {
        case CursorMode::Normal:  glfwMode = GLFW_CURSOR_NORMAL; break;
        case CursorMode::Disabled:glfwMode = GLFW_CURSOR_DISABLED; break;
        default: break;
    }
    glfwSetInputMode(window_, GLFW_CURSOR, glfwMode);
}

uint32_t Window::framebufferWidth() const {
    int width = 0;
    glfwGetFramebufferSize(window_, &width, nullptr);
    return static_cast<uint32_t>(width);
}

uint32_t Window::framebufferHeight() const {
    int height = 0;
    glfwGetFramebufferSize(window_, nullptr, &height);
    return static_cast<uint32_t>(height);
}

void Window::setTitle(const std::string& title) {
    title_ = title;
    glfwSetWindowTitle(window_, title.c_str());
}

std::vector<const char*> Window::requiredInstanceExtensions() const {
    uint32_t count = 0;
    const char** extensions = glfwGetRequiredInstanceExtensions(&count);
    return std::vector<const char*>(extensions, extensions + count);
}

VkSurfaceKHR Window::createSurface(VkInstance instance) const {
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (glfwCreateWindowSurface(instance, window_, nullptr, &surface) != 0) {
        throw std::runtime_error("failed to create window surface");
    }
    return surface;
}

double Window::consumeScrollDelta() const {
    double delta = scrollAccum_;
    scrollAccum_ = 0.0;
    return delta;
}

// ----------------------------------------------------------------------------
// Static GLFW trampolines — GLFW types never leave this translation unit.
// ----------------------------------------------------------------------------

void Window::framebufferResizeCallback(GLFWwindow* window, int width, int height) {
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self && self->onFramebufferResize) {
        self->onFramebufferResize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    }
}

void Window::scrollCallback(GLFWwindow* window, double /*xOffset*/, double yOffset) {
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if (self) {
        self->scrollAccum_ += yOffset;
    }
}

void Window::KeyCallback(GLFWwindow* window, int key, int, int action, int) {
    if(action != GLFW_PRESS) return;
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if(self && self->onKeyPress) self->onKeyPress(key);
}

void Window::mouseButtonCallback(GLFWwindow* window, int button, int action, int) {
    if(action != GLFW_PRESS) return;
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if(self && self->onMouseButtonPress) self->onMouseButtonPress(button);
}

void Window::windowFocusCallback(GLFWwindow* window, int focused) {
    if(focused) return;
    auto* self = static_cast<Window*>(glfwGetWindowUserPointer(window));
    if(self && self->onFocusLost) self->onFocusLost();
}

} // namespace platform
