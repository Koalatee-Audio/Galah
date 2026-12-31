#include "galah/Subgraph.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/RuntimeGraph.h"

namespace galah
{
namespace
{
bool Fail(std::string& error, std::string message)
{
  error = std::move(message);
  return false;
}

bool NormalizeRelativePath(const std::string& input, std::string& normalized, std::string& error)
{
  if (input.empty())
    return Fail(error, "subgraph path is empty");

  std::string text = input;

  for (char& character : text)
  {
    if (character == '\\')
      character = '/';
  }

  if (text.front() == '/' || text.find(':') != std::string::npos)
    return Fail(error, "subgraph path must be relative: " + input);

  std::vector<std::string> segments;
  std::size_t start = 0;

  while (start <= text.size())
  {
    const std::size_t slash = text.find('/', start);
    const std::string segment =
      text.substr(start, slash == std::string::npos ? std::string::npos : slash - start);

    if (segment.empty() || segment == ".")
    {
      // Skip repeated or current-directory separators.
    }
    else if (segment == "..")
    {
      if (segments.empty())
        return Fail(error, "subgraph path escapes the lab root: " + input);

      segments.pop_back();
    }
    else
    {
      segments.push_back(segment);
    }

    if (slash == std::string::npos)
      break;

    start = slash + 1;
  }

  if (segments.empty())
    return Fail(error, "subgraph path names no file: " + input);

  normalized.clear();

  for (const std::string& segment : segments)
  {
    if (!normalized.empty())
      normalized += '/';

    normalized += segment;
  }

  return true;
}
} // namespace

bool ResolveSubgraphPath(const std::string& currentPath, const std::string& reference,
                         std::string& resolved, std::string& error)
{
  error.clear();

  if (reference.empty())
    return Fail(error, "subgraph node has no referenced lab file");

  std::string combined;
  const std::size_t slash = currentPath.find_last_of('/');

  if (slash != std::string::npos)
    combined = currentPath.substr(0, slash + 1);

  combined += reference;
  return NormalizeRelativePath(combined, resolved, error);
}

bool ValidateSubgraphs(const GraphDesc& graph, const SubgraphLoader& loader,
                       std::vector<std::string>& errors)
{
  const std::vector<std::string> initialStack =
    loader.stack ? *loader.stack : std::vector<std::string>{};
  const auto validate = [&](const auto& self, const GraphDesc& current,
                            const std::string& currentPath,
                            std::vector<std::string>& stack) -> bool
  {
    bool ok = true;

    for (const NodeDesc& node : current.nodes)
    {
      if (!IsSubgraphNodeType(node.typeId))
        continue;

      const std::string context =
        "subgraph node \"" + std::to_string(node.id) + "\" (" + node.subgraphPath + ")";
      std::string resolved;
      std::string error;

      if (!ResolveSubgraphPath(currentPath, node.subgraphPath, resolved, error))
      {
        errors.push_back(context + ": " + error);
        ok = false;
        continue;
      }

      if (std::find(stack.begin(), stack.end(), resolved) != stack.end())
      {
        errors.push_back(context + ": reference cycle through " + resolved);
        ok = false;
        continue;
      }

      if (!loader.load || !loader.parse)
      {
        errors.push_back(context + ": subgraph loading is not configured");
        ok = false;
        continue;
      }

      std::string json;
      GraphDesc child;

      if (!loader.load(resolved, json, error))
      {
        errors.push_back(context + ": " + (error.empty() ? "cannot load " + resolved : error));
        ok = false;
        continue;
      }

      if (!loader.parse(json, child, error))
      {
        errors.push_back(context + ": " + (error.empty() ? "cannot parse " + resolved : error));
        ok = false;
        continue;
      }

      stack.push_back(resolved);
      const bool childOk = self(self, child, resolved, stack);
      stack.pop_back();
      ok = ok && childOk;
    }

    return ok;
  };

  std::vector<std::string> stack = initialStack;

  if (!loader.currentPath.empty() &&
      std::find(stack.begin(), stack.end(), loader.currentPath) == stack.end())
    stack.push_back(loader.currentPath);

  return validate(validate, graph, loader.currentPath, stack);
}

void RegisterSubgraph(ProcessorRegistry& registry, SubgraphLoader loader)
{
  auto shared = std::make_shared<SubgraphLoader>(std::move(loader));

  if (!shared->stack)
  {
    shared->stack = std::make_shared<std::vector<std::string>>();

    if (!shared->currentPath.empty())
      shared->stack->push_back(shared->currentPath);
  }

  registry.Register("subgraph",
                    [shared](const NodeDesc& node) -> std::unique_ptr<Processor>
  {
    if (!shared->load || !shared->parse)
      return nullptr;

    std::string resolved;
    std::string error;

    if (!ResolveSubgraphPath(shared->currentPath, node.subgraphPath, resolved, error))
      return nullptr;

    if (std::find(shared->stack->begin(), shared->stack->end(), resolved) !=
        shared->stack->end())
      return nullptr;

    std::string json;
    GraphDesc child;

    if (!shared->load(resolved, json, error) || !shared->parse(json, child, error))
      return nullptr;

    // Parent-selected paths for inner exposed_file slots ("n<index>" keys in
    // the subgraph node state) override the inner loader's file state.
    for (std::size_t index = 0; index < child.nodes.size(); ++index)
    {
      if (!IsFileExposedNodeType(child.nodes[index].typeId))
        continue;

      const std::string slot = "n" + std::to_string(index);
      const auto selected = node.state.find(slot);

      if (selected == node.state.end() || selected->second.empty())
        continue;

      for (const FileWire& wire : child.fileWires)
      {
        if (wire.fromNode != static_cast<int>(index))
          continue;

        if (wire.toNode >= 0 && wire.toNode < static_cast<int>(child.nodes.size()) &&
            !wire.toSlot.empty())
          child.nodes[static_cast<std::size_t>(wire.toNode)].state[wire.toSlot] = selected->second;

        break;
      }
    }

    SubgraphLoader childLoader = *shared;
    childLoader.currentPath = resolved;
    childLoader.stack = std::make_shared<std::vector<std::string>>(*shared->stack);
    childLoader.stack->push_back(resolved);

    ProcessorRegistry childRegistry =
      shared->makeBaseRegistry ? shared->makeBaseRegistry() : ProcessorRegistry{};
    RegisterSubgraph(childRegistry, std::move(childLoader));

    CompileResult compiled = Compile(child, childRegistry);

    if (!compiled.graph)
      return nullptr;

    std::unique_ptr<Processor> processor = std::move(compiled.graph);
    return processor;
  });
}
} // namespace galah
