// eden - Child of Eden, recompiled with ReXGlue
#include <rex/app/title_app.h>

#include "src/eden_hooks.h"
#include "generated/default/eden_init.h"

class EdenApp : public rex::app::TitleApp {
 public:
  EdenApp() : TitleApp("eden", GetRecompiledModule()) {}

  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    EdenAddTestMenu(GetUI());
    return TitleApp::OnTitleLaunch(title);
  }
};

REX_TITLE_APP(EdenApp)
