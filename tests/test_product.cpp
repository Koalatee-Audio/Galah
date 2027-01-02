#include "galah/Product.h"

#include <cstddef>
#include <limits>
#include <vector>

#include "galah/Graph.h"
#include "test_harness.h"

void RunProductChecks()
{
  // Host domain classification: Boolean is a toggle, a labelled stepped
  // integer range is a choice (labels follow the range, default snaps), and
  // anything else stays continuous.
  {
    galah::ExposedParameter toggle;
    toggle.flags =
      galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean;
    toggle.minValue = 0.0;
    toggle.maxValue = 1.0;
    toggle.defaultValue = 0.7;
    const galah::HostParameterDomain toggleDomain =
      galah::HostParameterDomainOf(toggle);
    CHECK(toggleDomain.kind == galah::HostParameterDomain::Kind::Toggle);
    CHECK_EQ(toggleDomain.defaultValue, 1.0);
    CHECK_EQ(toggleDomain.valueLabels.size(), std::size_t{2});

    if (toggleDomain.valueLabels.size() == 2)
    {
      CHECK_EQ(toggleDomain.valueLabels[0], std::string("Off"));
      CHECK_EQ(toggleDomain.valueLabels[1], std::string("On"));
    }

    galah::ExposedParameter choice;
    choice.flags = galah::ParameterFlags::Stepped;
    choice.valueLabels = {"One", "Two", "Three"};
    choice.minValue = 1.0;
    choice.maxValue = 3.0;
    choice.defaultValue = 99.0;
    const galah::HostParameterDomain choiceDomain =
      galah::HostParameterDomainOf(choice);
    CHECK(choiceDomain.kind == galah::HostParameterDomain::Kind::Choice);
    CHECK_EQ(choiceDomain.minValue, 1.0);
    CHECK_EQ(choiceDomain.maxValue, 3.0);
    CHECK_EQ(choiceDomain.defaultValue, 3.0);
    CHECK_EQ(choiceDomain.valueLabels.size(), std::size_t{3});

    // A range narrower than the label list truncates the choice domain.
    galah::ExposedParameter truncated;
    truncated.flags = galah::ParameterFlags::Stepped;
    truncated.valueLabels = {"A", "B", "C"};
    truncated.minValue = 0.0;
    truncated.maxValue = 1.0;
    truncated.defaultValue = 1.9;
    const galah::HostParameterDomain truncatedDomain =
      galah::HostParameterDomainOf(truncated);
    CHECK(truncatedDomain.kind == galah::HostParameterDomain::Kind::Choice);
    CHECK_EQ(truncatedDomain.maxValue, 1.0);
    CHECK_EQ(truncatedDomain.defaultValue, 1.0);
    CHECK_EQ(truncatedDomain.valueLabels.size(), std::size_t{2});

    galah::ExposedParameter fractional;
    fractional.flags = galah::ParameterFlags::Stepped;
    fractional.valueLabels = {"A", "B"};
    fractional.minValue = 0.0;
    fractional.maxValue = 0.5;
    fractional.defaultValue = 0.0;
    CHECK(galah::HostParameterDomainOf(fractional).kind ==
          galah::HostParameterDomain::Kind::Continuous);
  }

  // The exposed parameter view is derived from explicit exposed graph nodes,
  // sorted by (displayOrder, node index), with the default coming from the
  // node's value parameter.
  {
    galah::GraphDesc graph;
    galah::NodeDesc mix;
    mix.typeId = "exposed_value";
    mix.id = 3;
    mix.parameters = {{"value", 0.25}};
    mix.name = "Mix";
    mix.exposure.id = "mix";
    mix.exposure.group = "Amp";
    mix.exposure.minValue = 0.0;
    mix.exposure.maxValue = 1.0;
    mix.exposure.skew = 2.0;
    mix.exposure.unit = "%";
    mix.exposure.displayScale = 100.0;
    mix.exposure.flags = galah::ParameterFlags::Stepped;
    mix.exposure.valueLabels = {"Dry", "Wet"};

    galah::NodeDesc level;
    level.typeId = "exposed_output";
    level.id = 4;
    level.name = "Level";
    level.exposure.id = "level";
    level.exposure.minValue = 0.0;
    level.exposure.maxValue = 1.0;
    level.exposure.flags = galah::ParameterFlags::Output;

    galah::NodeDesc internal;
    internal.typeId = "value";
    internal.id = 5;
    internal.parameters = {{"value", 0.5}};
    internal.exposure.id = "ignored";

    graph.nodes = {mix, level, internal};

    const std::vector<galah::ExposedParameter> parameters =
      galah::DeriveExposedParameters(graph);
    CHECK_EQ(parameters.size(), std::size_t{2});

    if (parameters.size() == 2)
    {
      CHECK_EQ(parameters[0].id, std::string("mix"));
      CHECK_EQ(parameters[0].path, std::string("n0/value"));
      CHECK_EQ(parameters[0].name, std::string("Mix"));
      CHECK_EQ(parameters[0].defaultValue, 0.25);
      CHECK_EQ(parameters[0].displayScale, 100.0);
      CHECK_EQ(parameters[0].valueLabels.size(), std::size_t{2});
      CHECK(!galah::HasFlag(parameters[0].flags, galah::ParameterFlags::Output));
      CHECK_EQ(parameters[1].id, std::string("level"));
      CHECK_EQ(parameters[1].path, std::string("n1/value"));
      CHECK_EQ(parameters[1].name, std::string("Level"));
      CHECK(galah::HasFlag(parameters[1].flags, galah::ParameterFlags::Output));
    }

    std::vector<galah::ProductError> errors;
    CHECK(galah::ValidateExposedParameters(graph, nullptr, errors));
    CHECK_EQ(errors.size(), std::size_t{0});

    graph.nodes[0].exposure.id = "level";
    graph.nodes[0].exposure.skew = 0.0;
    graph.nodes[0].parameters[0].value = 2.0;
    CHECK(!galah::ValidateExposedParameters(graph, nullptr, errors));
    CHECK_EQ(errors.size(), std::size_t{3});
  }

  // Exposed files are derived from exposed_file nodes and file wires, and
  // validation requires unique ids/names and a wired target slot.
  {
    galah::GraphDesc graph;
    galah::NodeDesc exposed;
    exposed.typeId = "exposed_file";
    exposed.name = "Amp model";
    exposed.fileExposure.id = "model";
    exposed.fileExposure.group = "Amp";
    exposed.fileExposure.extension = "nam";
    galah::NodeDesc loader;
    loader.typeId = "nam_loader";
    loader.state["file"] = "C:/models/amp.nam";
    graph.nodes = {exposed, loader};
    graph.fileWires = {{0, 1, "file"}};

    const std::vector<galah::ExposedFile> files = galah::DeriveExposedFiles(graph);
    CHECK_EQ(files.size(), std::size_t{1});

    if (files.size() == 1)
    {
      CHECK_EQ(files[0].id, std::string("model"));
      CHECK_EQ(files[0].name, std::string("Amp model"));
      CHECK_EQ(files[0].extension, std::string("nam"));
      CHECK_EQ(files[0].path, std::string("C:/models/amp.nam"));
      CHECK_EQ(files[0].targetNode, 1);
      CHECK_EQ(files[0].targetSlot, std::string("file"));
    }

    std::vector<galah::ProductError> errors;
    CHECK(galah::ValidateExposedFiles(graph, errors));

    graph.fileWires.clear();
    CHECK(!galah::ValidateExposedFiles(graph, errors));
    errors.clear();

    // An unnamed exposed file falls back to "File" and validates.
    graph.nodes[0].name.clear();
    graph.fileWires = {{0, 1, "file"}};
    CHECK(galah::ValidateExposedFiles(graph, errors));
    errors.clear();
    CHECK_EQ(galah::DeriveExposedFiles(graph)[0].name, std::string("File"));

    // A numeric exposure id and a file exposure id cannot collide.
    graph.nodes[0].name = "Amp model";
    graph.nodes.push_back(galah::NodeDesc{.typeId = "exposed_value"});
    graph.nodes[2].exposure.id = "model";
    CHECK(!galah::ValidateExposedFiles(graph, errors));
  }

  // Exposed actions are derived from exposed_action nodes and action wires,
  // and validation requires unique ids and a wired target action slot.
  {
    galah::GraphDesc graph;
    galah::NodeDesc exposed;
    exposed.typeId = "exposed_action";
    exposed.name = "Normalize NAM";
    exposed.actionExposure.id = "normalize_nam";
    galah::NodeDesc normalize;
    normalize.typeId = "level_normalize";
    graph.nodes = {exposed, normalize};
    graph.actionWires = {{0, 1, "calibrate"}};

    const std::vector<galah::ExposedAction> actions = galah::DeriveExposedActions(graph);
    CHECK_EQ(actions.size(), std::size_t{1});

    if (actions.size() == 1)
    {
      CHECK_EQ(actions[0].id, std::string("normalize_nam"));
      CHECK_EQ(actions[0].name, std::string("Normalize NAM"));
      CHECK_EQ(actions[0].targetNode, 1);
      CHECK_EQ(actions[0].targetSlot, std::string("calibrate"));
    }

    std::vector<galah::ProductError> errors;
    CHECK(galah::ValidateExposedActions(graph, errors));

    graph.actionWires.clear();
    CHECK(!galah::ValidateExposedActions(graph, errors));
    errors.clear();

    // An unnamed exposed action falls back to "Action" and validates.
    graph.nodes[0].name.clear();
    graph.actionWires = {{0, 1, "calibrate"}};
    CHECK(galah::ValidateExposedActions(graph, errors));
    errors.clear();
    CHECK_EQ(galah::DeriveExposedActions(graph)[0].name, std::string("Action"));

    // Action ids cannot collide with numeric or file exposure ids.
    graph.nodes.push_back(galah::NodeDesc{.typeId = "exposed_value"});
    graph.nodes[2].exposure.id = "normalize_nam";
    CHECK(!galah::ValidateExposedActions(graph, errors));
    errors.clear();
    graph.nodes[2].exposure.id = "other";
    graph.nodes.push_back(galah::NodeDesc{.typeId = "exposed_file"});
    graph.nodes[3].fileExposure.id = "normalize_nam";
    CHECK(!galah::ValidateExposedActions(graph, errors));
  }

  // Exposed views sort by (displayOrder, node index) while value paths stay
  // tied to the real node index.
  {
    galah::GraphDesc graph;
    graph.nodes.resize(3);
    graph.nodes[0].typeId = "exposed_value";
    graph.nodes[0].exposure.id = "z";
    graph.nodes[0].displayOrder = 5;
    graph.nodes[1].typeId = "exposed_value";
    graph.nodes[1].exposure.id = "y";
    graph.nodes[1].displayOrder = 1;
    graph.nodes[2].typeId = "exposed_value";
    graph.nodes[2].exposure.id = "x";
    graph.nodes[2].displayOrder = 1;

    const std::vector<galah::ExposedParameter> parameters =
      galah::DeriveExposedParameters(graph);
    CHECK_EQ(parameters.size(), std::size_t{3});

    if (parameters.size() == 3)
    {
      CHECK_EQ(parameters[0].id, std::string("y"));
      CHECK_EQ(parameters[0].path, std::string("n1/value"));
      CHECK_EQ(parameters[1].id, std::string("x"));
      CHECK_EQ(parameters[1].path, std::string("n2/value"));
      CHECK_EQ(parameters[2].id, std::string("z"));
      CHECK_EQ(parameters[2].path, std::string("n0/value"));
    }

    galah::GraphDesc filesGraph;
    galah::NodeDesc fileLate;
    fileLate.typeId = "exposed_file";
    fileLate.fileExposure.id = "late";
    fileLate.displayOrder = 4;
    galah::NodeDesc fileEarly;
    fileEarly.typeId = "exposed_file";
    fileEarly.fileExposure.id = "early";
    fileEarly.displayOrder = 2;
    filesGraph.nodes = {fileLate, fileEarly};
    const std::vector<galah::ExposedFile> files = galah::DeriveExposedFiles(filesGraph);
    CHECK_EQ(files.size(), std::size_t{2});

    if (files.size() == 2)
    {
      CHECK_EQ(files[0].id, std::string("early"));
      CHECK_EQ(files[1].id, std::string("late"));
    }

    galah::GraphDesc actionsGraph;
    galah::NodeDesc actionLate;
    actionLate.typeId = "exposed_action";
    actionLate.actionExposure.id = "late";
    actionLate.displayOrder = 3;
    galah::NodeDesc actionEarly;
    actionEarly.typeId = "exposed_action";
    actionEarly.actionExposure.id = "early";
    actionEarly.displayOrder = 3;
    actionsGraph.nodes = {actionLate, actionEarly};
    const std::vector<galah::ExposedAction> actions =
      galah::DeriveExposedActions(actionsGraph);
    CHECK_EQ(actions.size(), std::size_t{2});

    if (actions.size() == 2)
    {
      // Ties fall back to node index.
      CHECK_EQ(actions[0].id, std::string("late"));
      CHECK_EQ(actions[1].id, std::string("early"));
    }
  }

  // Exposure derivation from a ParameterDesc copies the bounded domain,
  // unit, scale, labels and relevant flags, and handles Boolean, output and
  // unbounded parameters.
  {
    galah::ParameterDesc drive;
    drive.id = "drive";
    drive.name = "Drive";
    drive.minValue = -24.0;
    drive.maxValue = 24.0;
    drive.defaultValue = 0.0;
    drive.unit = "dB";
    drive.displayScale = 100.0;
    drive.flags = galah::ParameterFlags::Stepped | galah::ParameterFlags::Hidden |
                  galah::ParameterFlags::RequiresPrepare;
    drive.valueLabels = {"Low", "High"};

    galah::DerivedExposure derived = galah::DeriveExposureFromParameter(drive, 6.0);
    CHECK(!derived.output);
    CHECK_EQ(derived.value, 6.0);
    CHECK_EQ(derived.config.id, std::string("drive"));
    CHECK_EQ(derived.config.minValue, -24.0);
    CHECK_EQ(derived.config.maxValue, 24.0);
    CHECK_EQ(derived.config.unit, std::string("dB"));
    CHECK_EQ(derived.config.displayScale, 100.0);
    CHECK_EQ(derived.config.skew, 1.0);
    CHECK_EQ(derived.config.flags,
             galah::ParameterFlags::Stepped | galah::ParameterFlags::Hidden);
    CHECK_EQ(derived.config.valueLabels.size(), std::size_t{2});

    galah::ParameterDesc toggle;
    toggle.id = "bypass";
    toggle.name = "Bypass";
    toggle.minValue = 0.0;
    toggle.maxValue = 1.0;
    toggle.flags = galah::ParameterFlags::Boolean;
    derived = galah::DeriveExposureFromParameter(toggle, 0.75);
    CHECK_EQ(derived.value, 1.0);
    CHECK(derived.config.flags == (galah::ParameterFlags::Stepped |
                                   galah::ParameterFlags::Boolean));
    CHECK_EQ(derived.config.valueLabels.size(), std::size_t{2});

    if (derived.config.valueLabels.size() == 2)
    {
      CHECK_EQ(derived.config.valueLabels[0], std::string("Off"));
      CHECK_EQ(derived.config.valueLabels[1], std::string("On"));
    }

    galah::ParameterDesc output;
    output.id = "levelL";
    output.name = "Left Level";
    output.minValue = -60.0;
    output.maxValue = 0.0;
    output.unit = "dB";
    output.flags = galah::ParameterFlags::Output | galah::ParameterFlags::Stepped;
    derived = galah::DeriveExposureFromParameter(output, -12.0);
    CHECK(derived.output);
    CHECK_EQ(derived.value, -12.0);
    CHECK_EQ(derived.config.flags, galah::ParameterFlags::Stepped);

    galah::ParameterDesc unbounded;
    unbounded.id = "scale";
    unbounded.name = "Scale";
    unbounded.minValue = -std::numeric_limits<double>::infinity();
    unbounded.maxValue = std::numeric_limits<double>::infinity();
    unbounded.defaultValue = 1.0;
    derived = galah::DeriveExposureFromParameter(unbounded, 2.5);
    CHECK_EQ(derived.value, 2.5);
    CHECK_EQ(derived.config.minValue, 1.5);
    CHECK_EQ(derived.config.maxValue, 3.5);

    unbounded.minValue = -10.0;
    unbounded.maxValue = std::numeric_limits<double>::infinity();
    derived = galah::DeriveExposureFromParameter(unbounded, 2.0);
    CHECK_EQ(derived.config.minValue, -10.0);
    CHECK_EQ(derived.config.maxValue, 3.0);

    derived = galah::DeriveExposureFromParameter(
      unbounded, std::numeric_limits<double>::quiet_NaN());
    CHECK_EQ(derived.value, 1.0);
    CHECK_EQ(derived.config.minValue, -10.0);
    CHECK_EQ(derived.config.maxValue, 2.0);
  }

  // Product versions are numeric MAJOR.MINOR.PATCH within iPlug's packed
  // 16/8/8-bit limits.
  {
    galah::ProductVersion version;
    CHECK(galah::ParseProductVersion("0.1.0", version));
    CHECK_EQ(version.major, 0);
    CHECK_EQ(version.minor, 1);
    CHECK_EQ(version.patch, 0);

    CHECK(galah::ParseProductVersion("65535.255.255", version));
    CHECK_EQ(version.major, 65535);
    CHECK_EQ(version.minor, 255);
    CHECK_EQ(version.patch, 255);

    CHECK(!galah::ParseProductVersion("1.2", version));
    CHECK(!galah::ParseProductVersion("1.2.3.4", version));
    CHECK(!galah::ParseProductVersion("v1.2.3", version));
    CHECK(!galah::ParseProductVersion("1.2.x", version));
    CHECK(!galah::ParseProductVersion("", version));
    CHECK(!galah::ParseProductVersion("65536.0.0", version));
    CHECK(!galah::ParseProductVersion("1.256.0", version));
    CHECK(!galah::ParseProductVersion("1.0.256", version));
  }

  // Metadata validation checks the name, four-character id and version.
  {
    galah::ProductMetadata metadata;
    std::vector<galah::ProductError> errors;
    CHECK(!galah::ValidateProductMetadata(metadata, errors));
    CHECK_EQ(errors.size(), std::size_t{1});

    metadata.name = "Product";
    metadata.uniqueId = "TooLong";
    errors.clear();
    CHECK(!galah::ValidateProductMetadata(metadata, errors));
    CHECK_EQ(errors.size(), std::size_t{1});

    metadata.uniqueId = "Prdt";
    metadata.version = "one";
    errors.clear();
    CHECK(!galah::ValidateProductMetadata(metadata, errors));
    CHECK_EQ(errors.size(), std::size_t{1});

    metadata.version = "1.2.3";
    errors.clear();
    CHECK(galah::ValidateProductMetadata(metadata, errors));
    CHECK_EQ(errors.size(), std::size_t{0});
  }
}
