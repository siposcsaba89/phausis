#pragma once
#include <memory>
#include <RmlUi/Core/Element.h>

namespace desktop
{

/// Null after the element is gone. The library of RmlUi exports neither the default nor the copy constructor of
/// Rml::ObserverPtr, so this one only moves it.
class ElementPointer
{
public:
    ElementPointer() = default;
    explicit ElementPointer(Rml::Element & element) :
        m_element(std::make_shared<const Rml::ObserverPtr<Rml::Element>>(element.GetObserverPtr())) {}

    Rml::Element * get() const { return m_element ? m_element->get() : nullptr; }
    Rml::Element * operator->() const { return get(); }
    explicit operator bool() const { return get(); }
    void reset() { m_element.reset(); }
private:
    std::shared_ptr<const Rml::ObserverPtr<Rml::Element>> m_element;
};

}
