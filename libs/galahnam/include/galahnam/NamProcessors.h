#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "galah/Processor.h"

#ifdef GALAH_HAVE_NAM
namespace galah
{
/**
 * A Neural Amp Modeler model as a graph node: mono in, mono out.
 *
 * LoadModel() is an off-audio-thread operation and must not run concurrently
 * with Process(). It may be called before or after Prepare(): without a setup
 * yet, the model activates on the next Prepare(). A loaded model that changes
 * the latency needs a new Prepare() before the graph can compensate for it.
 */
class NamModelProcessor final : public Processor
{
public:
  NamModelProcessor();
  ~NamModelProcessor() override;
  NamModelProcessor(const NamModelProcessor&) = delete;
  NamModelProcessor& operator=(const NamModelProcessor&) = delete;

  std::string_view TypeId() const override;
  int NumInputPorts() const override;
  int NumOutputPorts() const override;
  ChannelLayout InputLayout(int port) const override;
  ChannelLayout OutputLayout(int port) const override;

  /** One parameter: `lite` (0 = full, 1 = lite; RequiresPrepare). */
  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  int LatencySamples() const override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

  /** Off the audio thread; requires a prior Prepare() for the setup. */
  bool LoadModel(const std::string& path, std::string& error);
  void ClearModel();
  bool HasModel() const;

  /** True when the loaded model has lite/full variants. */
  bool IsSlimmable() const;
  /** Off the audio thread, not concurrent with Process(): 0 = lite, 1 = full. */
  void SetSlimmableSize(double size);

private:
  class Impl;
  std::unique_ptr<Impl> mImpl;
  const std::atomic<double>* mParameters = nullptr;
};

/**
 * A NAM model node whose model file is selectable from the product UI: same
 * audio behavior as NamModelProcessor, plus a "file" slot driven by an
 * exposed_file node. The selected path lives in the node's opaque state.
 */
class NamLoaderProcessor final : public Processor
{
public:
  NamLoaderProcessor();
  ~NamLoaderProcessor() override;
  NamLoaderProcessor(const NamLoaderProcessor&) = delete;
  NamLoaderProcessor& operator=(const NamLoaderProcessor&) = delete;

  std::string_view TypeId() const override;
  int NumInputPorts() const override;
  int NumOutputPorts() const override;
  ChannelLayout InputLayout(int port) const override;
  ChannelLayout OutputLayout(int port) const override;
  /** Follows the incoming wire: mono uses one model instance, stereo runs one
   *  instance per channel. */
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override;
  bool HasFileSlot(std::string_view slot) const override;

  /** Same parameter as NamModelProcessor: `lite` (RequiresPrepare). */
  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override;

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  int LatencySamples() const override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

  bool LoadModel(const std::string& path, std::string& error);
  void ClearModel();
  bool HasModel() const;
  bool IsSlimmable() const;
  void SetSlimmableSize(double size);

private:
  class Impl;
  std::unique_ptr<Impl> mImpl;
  ChannelLayout mLayout = ChannelLayout::Mono;
};

/**
 * An impulse-response convolution as a graph node: mono in, mono out.
 * Same lifecycle rules as NamModelProcessor.
 */
class IrProcessor final : public Processor
{public:
  IrProcessor();
  ~IrProcessor() override;
  IrProcessor(const IrProcessor&) = delete;
  IrProcessor& operator=(const IrProcessor&) = delete;

  std::string_view TypeId() const override;
  int NumInputPorts() const override;
  int NumOutputPorts() const override;
  ChannelLayout InputLayout(int port) const override;
  ChannelLayout OutputLayout(int port) const override;

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  int LatencySamples() const override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

  /** Off the audio thread; requires a prior Prepare() for the setup. */
  bool LoadIR(const std::string& path, std::string& error);
  void ClearIR();
  bool HasIR() const;

private:
  class Impl;
  std::unique_ptr<Impl> mImpl;
};

/**
 * An impulse response whose file is selectable from the product UI: same audio
 * behavior as IrProcessor, plus a "file" slot driven by an exposed_file node.
 */
class IrLoaderProcessor final : public Processor
{
public:
  IrLoaderProcessor();
  ~IrLoaderProcessor() override;
  IrLoaderProcessor(const IrLoaderProcessor&) = delete;
  IrLoaderProcessor& operator=(const IrLoaderProcessor&) = delete;

  std::string_view TypeId() const override;
  int NumInputPorts() const override;
  int NumOutputPorts() const override;
  ChannelLayout InputLayout(int port) const override;
  ChannelLayout OutputLayout(int port) const override;
  /** Follows the incoming wire: mono uses one convolution, stereo runs the
   *  same mono IR per channel. */
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override;
  bool HasFileSlot(std::string_view slot) const override;

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  int LatencySamples() const override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

  bool LoadIR(const std::string& path, std::string& error);
  void ClearIR();
  bool HasIR() const;

private:
  class Impl;
  std::unique_ptr<Impl> mImpl;
  ChannelLayout mLayout = ChannelLayout::Mono;
};

/**
 * A mono-to-stereo impulse response as a graph node: one mono input, two mono
 * outputs (left, right). Only IRs with two output channels are accepted; a
 * mono IR belongs on IrProcessor. Same lifecycle rules as NamModelProcessor.
 */
class StereoIrProcessor final : public Processor
{
public:
  StereoIrProcessor();
  ~StereoIrProcessor() override;
  StereoIrProcessor(const StereoIrProcessor&) = delete;
  StereoIrProcessor& operator=(const StereoIrProcessor&) = delete;

  std::string_view TypeId() const override;
  int NumInputPorts() const override;
  int NumOutputPorts() const override;
  ChannelLayout InputLayout(int port) const override;
  ChannelLayout OutputLayout(int port) const override;

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  int LatencySamples() const override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

  /** Off the audio thread; requires a prior Prepare() for the setup. */
  bool LoadIR(const std::string& path, std::string& error);
  void ClearIR();
  bool HasIR() const;

private:
  class Impl;
  std::unique_ptr<Impl> mImpl;
};
} // namespace galah
#endif // GALAH_HAVE_NAM
