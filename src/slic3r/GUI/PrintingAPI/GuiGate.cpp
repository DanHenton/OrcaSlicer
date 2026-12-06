#include "GuiGate.hpp"

#include <wx/app.h>
#include <wx/window.h>

namespace Slic3r { namespace GUI { namespace PrintingAPI {

void GuiGate::post(std::function<void()> fn)
{
    // CallAfter keeps Plater/config access on the UI thread (same pattern as MaxEllis UiTaskGate).
    if (wxTheApp) {
        wxTheApp->CallAfter(std::move(fn));
        return;
    }
    fn();
}

}}} // namespace Slic3r::GUI::PrintingAPI
