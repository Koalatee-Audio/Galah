#include "galahhost/ProductState.h"

#include <vector>

#include "galah/GraphState.h"
#include "test_harness.h"

void RunProductStateChecks()
{
  using galah::host::LoadProductState;
  using galah::host::ProductState;
  using galah::host::ProductStateError;
  using galah::host::ProductStateErrorCode;
  using galah::host::SaveProductState;

  // The graph chunk and every parameter value round-trip.
  {
    ProductState state;
    state.graph = {1, 2, 3, 4, 5};
    state.parameters = {0.0, -6.5, 1.0};

    ProductState loaded;
    ProductStateError error;
    CHECK(LoadProductState(SaveProductState(state), loaded, error));
    CHECK(loaded.graph == state.graph);
    CHECK_EQ(static_cast<int>(loaded.parameters.size()), 3);
    CHECK_EQ(loaded.parameters[1], -6.5);
  }

  // An empty state round-trips too.
  {
    ProductState loaded;
    ProductStateError error;
    CHECK(LoadProductState(SaveProductState({}), loaded, error));
    CHECK(loaded.graph.empty());
    CHECK(loaded.parameters.empty());
  }

  // The outer state stays v2 while the embedded graph chunk migrates: a v9
  // graph chunk (no node names) loads through the graph upgrade, and the
  // current graph chunk round-trips node names.
  {
    const std::vector<unsigned char> legacyGraph = {
      'G', 'L', 'S', 'G', 9, 0, 0, 0,
      0, 0, 0, 0, // nodes
      0, 0, 0, 0, // wires
      0, 0, 0, 0, // inputs
      0, 0, 0, 0, // outputs
      0, 0, 0, 0, // control wires
      0, 0, 0, 0, // file wires
    };
    ProductState state;
    state.graph = legacyGraph;
    state.parameters = {0.25};
    const std::vector<unsigned char> blob = SaveProductState(state);
    CHECK_EQ(static_cast<int>(blob[4]), 2);

    ProductState loaded;
    ProductStateError error;
    CHECK(LoadProductState(blob, loaded, error));
    CHECK(loaded.graph == legacyGraph);

    galah::GraphDesc graph;
    galah::GraphStateError graphError;
    CHECK(galah::LoadGraphState(loaded.graph, graph, graphError));
    CHECK(graph.nodes.empty());

    galah::GraphDesc named;
    named.nodes.resize(1);
    named.nodes[0].id = 7;
    named.nodes[0].typeId = "gain";
    named.nodes[0].name = "Input trim";
    state.graph = galah::SaveGraphState(named);
    CHECK(galah::LoadGraphState(state.graph, graph, graphError));
    CHECK_EQ(static_cast<int>(graph.nodes.size()), 1);
    CHECK_EQ(graph.nodes[0].name, std::string("Input trim"));
  }

  // A different version is rejected as a whole, never reinterpreted; old
  // pre-split v1 blobs are rejected too.
  {
    for (const unsigned char version : {static_cast<unsigned char>(1),
                                        static_cast<unsigned char>(99)})
    {
      std::vector<unsigned char> blob = SaveProductState({});
      blob[4] = version; // the version is the first U32 after the magic
      ProductState loaded;
      ProductStateError error;
      CHECK(!LoadProductState(blob, loaded, error));
      CHECK(error.code == ProductStateErrorCode::UnknownVersion);
    }
  }

  // A blob that is not ours is rejected.
  {
    std::vector<unsigned char> blob = SaveProductState({});
    blob[0] = 'X';
    ProductState loaded;
    ProductStateError error;
    CHECK(!LoadProductState(blob, loaded, error));
    CHECK(error.code == ProductStateErrorCode::InvalidData);
  }

  // Truncation anywhere fails cleanly instead of reading past the end.
  {
    const std::vector<unsigned char> whole = SaveProductState(
      {.graph = {9, 8, 7}, .parameters = {0.25, 0.5}});

    for (std::size_t size = 0; size < whole.size(); ++size)
    {
      const std::vector<unsigned char> truncated(whole.begin(),
                                                whole.begin() + static_cast<std::ptrdiff_t>(size));
      ProductState loaded;
      ProductStateError error;
      CHECK(!LoadProductState(truncated, loaded, error));
      CHECK(!error.message.empty());
    }
  }

  // Trailing bytes are a bug in the writer, not something to ignore.
  {
    std::vector<unsigned char> blob = SaveProductState({});
    blob.push_back(0);
    ProductState loaded;
    ProductStateError error;
    CHECK(!LoadProductState(blob, loaded, error));
    CHECK(error.code == ProductStateErrorCode::InvalidData);
  }
}
