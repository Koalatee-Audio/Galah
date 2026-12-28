// clap-state-check: a minimal CLAP host that verifies a plugin's state
// round-trip without a DAW.
//
// It loads the module, creates the first plugin, activates it, then:
//   1. saves the state to a memory blob,
//   2. changes the first automatable parameter through the params extension,
//   3. loads the saved state back,
//   4. checks the parameter value returned and that a second save is
//      byte-identical to the first.
//
// The host exposes no extensions: enough for a release-built plugin, which
// only needs the core ABI for this check.
//
// Usage: clap_state_check <plugin.clap>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <clap/clap.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace
{
// ---------------------------------------------------------------------------
// The host.
// ---------------------------------------------------------------------------
const void* HostGetExtension(const clap_host*, const char*) { return nullptr; }
void HostRequestRestart(const clap_host*) {}
void HostRequestProcess(const clap_host*) {}
void HostRequestCallback(const clap_host*) {}

clap_host MakeHost()
{
  clap_host host{};
  host.clap_version = CLAP_VERSION;
  host.host_data = nullptr;
  host.name = "clap-state-check";
  host.vendor = "Galah";
  host.url = "";
  host.version = "1.0.0";
  host.get_extension = HostGetExtension;
  host.request_restart = HostRequestRestart;
  host.request_process = HostRequestProcess;
  host.request_callback = HostRequestCallback;
  return host;
}

// ---------------------------------------------------------------------------
// Memory streams for state save/load.
// ---------------------------------------------------------------------------
std::int64_t StreamWrite(const clap_ostream* stream, const void* buffer, std::uint64_t size)
{
  auto* bytes = static_cast<std::vector<char>*>(stream->ctx);
  const char* data = static_cast<const char*>(buffer);
  bytes->insert(bytes->end(), data, data + size);
  return static_cast<std::int64_t>(size);
}

struct ReadContext
{
  const std::vector<char>* bytes = nullptr;
  std::size_t position = 0;
};

std::int64_t StreamRead(const clap_istream* stream, void* buffer, std::uint64_t size)
{
  auto* context = static_cast<ReadContext*>(stream->ctx);
  const std::size_t available = context->bytes->size() - context->position;
  const std::size_t count = std::min<std::size_t>(available, static_cast<std::size_t>(size));

  if (count > 0)
  {
    std::memcpy(buffer, context->bytes->data() + context->position, count);
    context->position += count;
  }

  return static_cast<std::int64_t>(count);
}

// ---------------------------------------------------------------------------
// Events for the parameter change, and a sink for the plugin's output events.
// ---------------------------------------------------------------------------
struct EventList
{
  std::vector<clap_event_param_value> events;
  clap_input_events api{};
};

std::uint32_t EventsSize(const clap_input_events* list)
{
  return static_cast<std::uint32_t>(static_cast<const EventList*>(list->ctx)->events.size());
}

const clap_event_header* EventsGet(const clap_input_events* list, std::uint32_t index)
{
  const EventList* events = static_cast<const EventList*>(list->ctx);
  return index < events->events.size() ? &events->events[index].header : nullptr;
}

bool OutputTryPush(const clap_output_events*, const clap_event_header*) { return true; }

// ---------------------------------------------------------------------------
// Module loading.
// ---------------------------------------------------------------------------
void* LoadModule(const char* path)
{
#ifdef _WIN32
  const int length = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
  std::wstring wide(static_cast<std::size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, path, -1, wide.data(), length);
  return LoadLibraryW(wide.c_str());
#else
  return dlopen(path, RTLD_NOW | RTLD_LOCAL);
#endif
}

void UnloadModule(void* module)
{
#ifdef _WIN32
  FreeLibrary(static_cast<HMODULE>(module));
#else
  dlclose(module);
#endif
}

void* FindEntry(void* module)
{
#ifdef _WIN32
  return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(module), "clap_entry"));
#else
  return dlsym(module, "clap_entry");
#endif
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::fprintf(stderr, "usage: clap_state_check <plugin.clap>\n");
    return 2;
  }

  const char* path = argv[1];
  void* module = LoadModule(path);

  if (module == nullptr)
  {
    std::fprintf(stderr, "%s: cannot load the module\n", path);
    return 1;
  }

  int failures = 0;
  const auto* entry = static_cast<const clap_plugin_entry*>(FindEntry(module));

  if (entry == nullptr || !entry->init(path))
  {
    std::fprintf(stderr, "%s: no clap_entry or init failed\n", path);
    UnloadModule(module);
    return 1;
  }

  const auto* factory =
    static_cast<const clap_plugin_factory*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
  const clap_plugin_descriptor* descriptor =
    factory != nullptr && factory->get_plugin_count(factory) > 0
      ? factory->get_plugin_descriptor(factory, 0)
      : nullptr;

  if (descriptor == nullptr)
  {
    std::fprintf(stderr, "%s: no plugin in the module\n", path);
    entry->deinit();
    UnloadModule(module);
    return 1;
  }

  clap_host host = MakeHost();
  const clap_plugin* plugin = factory->create_plugin(factory, &host, descriptor->id);

  if (plugin == nullptr || !plugin->init(plugin))
  {
    std::fprintf(stderr, "%s: cannot create %s\n", path, descriptor->id);
    entry->deinit();
    UnloadModule(module);
    return 1;
  }

  constexpr double kSampleRate = 48000.0;
  plugin->activate(plugin, kSampleRate, 1, 512);
  plugin->start_processing(plugin);

  const auto* state = static_cast<const clap_plugin_state*>(plugin->get_extension(plugin, CLAP_EXT_STATE));
  const auto* params =
    static_cast<const clap_plugin_params*>(plugin->get_extension(plugin, CLAP_EXT_PARAMS));

  if (state == nullptr || params == nullptr)
  {
    std::fprintf(stderr, "%s: no state or params extension\n", path);
    failures = 1;
  }
  else
  {
    // 1. Save the state.
    std::vector<char> saved;
    clap_ostream ostream{&saved, StreamWrite};

    if (!state->save(plugin, &ostream))
    {
      std::fprintf(stderr, "%s: state save failed\n", path);
      failures = 1;
    }

    // 2. Change the first automatable parameter.
    clap_id parameterId = CLAP_INVALID_ID;
    clap_param_info info{};

    for (std::uint32_t index = 0; index < params->count(plugin); ++index)
    {
      if (params->get_info(plugin, index, &info) && (info.flags & CLAP_PARAM_IS_AUTOMATABLE))
      {
        parameterId = info.id;
        break;
      }
    }

    double original = 0.0;

    if (parameterId == CLAP_INVALID_ID || !params->get_value(plugin, parameterId, &original))
    {
      std::fprintf(stderr, "%s: no automatable parameter\n", path);
      failures = 1;
    }
    else
    {
      EventList events;
      clap_event_param_value event{};
      event.header.size = sizeof(event);
      event.header.type = CLAP_EVENT_PARAM_VALUE;
      event.param_id = parameterId;
      event.value = original > 0.5 ? 0.0 : 1.0;
      events.events.push_back(event);
      events.api.ctx = &events;
      events.api.size = EventsSize;
      events.api.get = EventsGet;

      clap_output_events output{nullptr, OutputTryPush};
      params->flush(plugin, &events.api, &output);

      double changed = 0.0;

      if (!params->get_value(plugin, parameterId, &changed) || changed == original)
      {
        std::fprintf(stderr, "%s: parameter %u did not change\n", path,
                     static_cast<unsigned>(parameterId));
        failures = 1;
      }

      // 3. Load the saved state back.
      ReadContext read{&saved, 0};
      clap_istream istream{&read, StreamRead};

      if (!state->load(plugin, &istream))
      {
        std::fprintf(stderr, "%s: state load failed\n", path);
        failures = 1;
      }

      // 4. The parameter is restored and a second save is identical.
      double restored = 0.0;
      params->get_value(plugin, parameterId, &restored);

      if (restored != original)
      {
        std::fprintf(stderr, "%s: parameter %u restored %f, expected %f\n", path,
                     static_cast<unsigned>(parameterId), restored, original);
        failures = 1;
      }

      std::vector<char> resaved;
      clap_ostream resaveStream{&resaved, StreamWrite};

      if (!state->save(plugin, &resaveStream) || saved != resaved)
      {
        std::fprintf(stderr, "%s: state does not round-trip\n", path);
        failures = 1;
      }
    }
  }

  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
  plugin->destroy(plugin);
  entry->deinit();
  UnloadModule(module);

  if (failures == 0)
    std::printf("%s: state round-trip ok\n", path);

  return failures == 0 ? 0 : 1;
}
