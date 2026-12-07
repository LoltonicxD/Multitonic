#include "core/ToolRegistry.h"

#include "tools/audio/AudioTool.h"
#include "tools/audioconv/AudioConvTool.h"
#include "tools/converter/ConverterTool.h"
#include "tools/document/DocumentTool.h"
#include "tools/downloader/DownloaderTool.h"
#include "tools/editor/EditorTool.h"
#include "tools/fillkey/FillKeyTool.h"
#include "tools/library/LibraryTool.h"
#include "tools/photo/PhotoTool.h"
#include "tools/removebg/RemoveBgTool.h"
#include "tools/resizer/ResizerTool.h"
#include "tools/schema/SchemaTool.h"
#include "tools/studio/StudioTool.h"
#include "tools/temptaff/TempTaffTool.h"

namespace mt {

ToolRegistry &ToolRegistry::instance()
{
    static ToolRegistry registry;
    return registry;
}

void ToolRegistry::registerBuiltinTools()
{
    auto &r = instance();
    if (!r.m_tools.empty())
        return;
    r.add(std::make_unique<LibraryTool>());
    r.add(std::make_unique<ConverterTool>());
    r.add(std::make_unique<EditorTool>());
    r.add(std::make_unique<AudioTool>());
    r.add(std::make_unique<PhotoTool>());
    r.add(std::make_unique<StudioTool>());
    r.add(std::make_unique<SchemaTool>());
    r.add(std::make_unique<DownloaderTool>());
    r.add(std::make_unique<AudioConvTool>());
    r.add(std::make_unique<RemoveBgTool>());
    r.add(std::make_unique<DocumentTool>());
    r.add(std::make_unique<FillKeyTool>());
    r.add(std::make_unique<ResizerTool>());
    r.add(std::make_unique<TempTaffTool>());
    // ➜ Les prochains outils s'ajoutent ici.
}

void ToolRegistry::add(std::unique_ptr<Tool> tool)
{
    m_tools.push_back(std::move(tool));
}

Tool *ToolRegistry::find(const QString &id) const
{
    for (const auto &t : m_tools)
        if (t->id() == id)
            return t.get();
    return nullptr;
}

} // namespace mt
