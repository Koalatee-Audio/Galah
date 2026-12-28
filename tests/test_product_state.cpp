#include "galahhost/ProductState.h"

#include <vector>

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
