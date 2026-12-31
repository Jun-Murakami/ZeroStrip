// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Version.h"
#include "util/DiagnosticLog.h"

#include <cmath>

ZeroStripAudioProcessor::ZeroStripAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput ("Input",     juce::AudioChannelSet::stereo(), true)
                         .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Output",    juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, juce::Identifier("ZeroStrip"), createParameterLayout()),
      bypass(*parameters.getRawParameterValue(zs::id::BYPASS.getParamID())),
      outputGain(*parameters.getRawParameterValue(zs::id::OUTPUT_GAIN.getParamID())),
      units(zs::createUnits(parameters)),
      slots(parameters),
      chain(units),
      currentLayout(slots.layout())
{
    // WebView 起動診断ログ + Linux 描画/起動緩和策（エディタ生成より前に実行）
    wvdiag::DiagnosticLog::install(ZEROSTRIP_PRODUCT_NAME, ZEROSTRIP_VERSION_STRING);

#if ZEROSTRIP_ENABLE_REMOTE
    // 作るだけでは通信しない。読み込みから 1.5 秒たってから JmRemote Hub を探し、見つけたらつなぐ
    //  （プラグインスキャンで一瞬だけ作られるインスタンスはつながらない）。
    remote = std::make_unique<jmremote::JuceRemoteSession>(*this, parameters, zs::remote::makeProduct(*this));
#endif
}

ZeroStripAudioProcessor::~ZeroStripAudioProcessor()
{
#if ZEROSTRIP_ENABLE_REMOTE
    remote.reset();
#endif
}

juce::AudioProcessorValueTreeState::ParameterLayout ZeroStripAudioProcessor::createParameterLayout()
{
    using namespace zs;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add(std::make_unique<juce::AudioParameterBool>(id::BYPASS, "Bypass", false));
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        id::OUTPUT_GAIN, "Output Gain", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel("dB")));
    // 表示だけのもの。オートメーションの一覧には出さない
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        id::VU_REFERENCE, "VU Reference", juce::NormalisableRange<float>(-24.0f, 0.0f, 1.0f), -18.0f,
        juce::AudioParameterFloatAttributes().withLabel("dBFS").withMeta(true).withAutomatable(false)));
    layout.add(std::make_unique<juce::AudioParameterChoice>(
        id::ACTIVE_SLOT, "Active Slot", juce::StringArray { "1", "2", "3", "4", "5" }, 0,
        juce::AudioParameterChoiceAttributes().withMeta(true).withAutomatable(false)));

    juce::StringArray contents { "Empty" };
    for (int unit = 0; unit < kNumUnits; ++unit)
        contents.add(unitName(unit));
    // Gate → Comp → EQ → Limit → 空
    for (int slot = 0; slot < kNumSlots; ++slot)
    {
        const int unit = slot < kNumEffectTypes ? unitIndex(static_cast<EffectType>(slot), 0) : kNoUnit;
        layout.add(std::make_unique<juce::AudioParameterChoice>(id::slot(slot), "Slot " + juce::String(slot + 1), contents,
                                                                slotValueFromUnit(unit)));
    }

    for (int unit = 0; unit < kNumUnits; ++unit)
        layout.add(createUnitParameters(unit));
    return layout;
}

const juce::String ZeroStripAudioProcessor::getName() const { return JucePlugin_Name; }
bool ZeroStripAudioProcessor::acceptsMidi() const           { return false; }
bool ZeroStripAudioProcessor::producesMidi() const          { return false; }
bool ZeroStripAudioProcessor::isMidiEffect() const          { return false; }
double ZeroStripAudioProcessor::getTailLengthSeconds() const{ return 0.0; }

int ZeroStripAudioProcessor::getNumPrograms() { return 1; }
int ZeroStripAudioProcessor::getCurrentProgram() { return 0; }
void ZeroStripAudioProcessor::setCurrentProgram(int) {}
const juce::String ZeroStripAudioProcessor::getProgramName(int) { return {}; }
void ZeroStripAudioProcessor::changeProgramName(int, const juce::String&) {}

juce::AudioProcessorParameter* ZeroStripAudioProcessor::getBypassParameter() const
{
    // LV2 では DAW のバイパスが別の口（lv2:enabled）で届き、ここで返したパラメータは毎ブロック上書きされて
    //  スマホから切り替えられない。返さなければ、DAW のバイパスは JUCE が、スマホのバイパスは processBlock が扱う
    if (wrapperType == wrapperType_LV2)
        return nullptr;
    return parameters.getParameter(zs::id::BYPASS.getParamID());
}

zs::EffectUnit* ZeroStripAudioProcessor::getUnitInSlot(int slot)
{
    if (slot < 0 || slot >= zs::kNumSlots)
        return nullptr;
    const int unit = slots.layout()[static_cast<size_t>(slot)];
    return unit == zs::kNoUnit ? nullptr : units[static_cast<size_t>(unit)].get();
}

ZeroStripAudioProcessor::VuLevels ZeroStripAudioProcessor::getVuLevels() const noexcept
{
    return { { vuMeters[0].getLatestDbFS(), vuMeters[1].getLatestDbFS() }, numVuChannels.load(std::memory_order_acquire) };
}

float ZeroStripAudioProcessor::outputGainTarget() const
{
    return juce::Decibels::decibelsToGain(outputGain.load());
}

void ZeroStripAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    const int numChannels = getMainBusNumOutputChannels();
    currentLayout = slots.layout();
    chain.prepare(sampleRate, numChannels, samplesPerBlock, currentLayout);
    outputGainLinear.reset(sampleRate, 0.02);
    outputGainLinear.setCurrentAndTargetValue(outputGainTarget());
    bypassSwitch.prepare(sampleRate, numChannels, samplesPerBlock, bypass.load() > 0.5f);
    for (auto& vu : vuMeters)
        vu.prepare(sampleRate, 0.005);
    numVuChannels.store(juce::jlimit(1, 2, numChannels), std::memory_order_release);
}

void ZeroStripAudioProcessor::releaseResources()
{
    for (auto& unit : units)
        unit->release();
    for (auto& vu : vuMeters)
        vu.reset();
}

bool ZeroStripAudioProcessor::isBusesLayoutSupported(const juce::AudioProcessor::BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainIn != mainOut)
        return false;
    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    // サイドチェイン入力（バス 1）はホスト側で ON/OFF。disabled / mono / stereo を許可。
    //  AAX は伝統的に mono key input、VST3/AU/CLAP は stereo もよく使う。
    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.inputBuses.getReference(1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void ZeroStripAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& /*midi*/)
{
    juce::ScopedNoDenormals noDenormals;

    // メインバス（in/out 共有メモリ）とサイドチェインバスを分ける。
    //  getBusBuffer は中身を持たない AudioBuffer を返すので、メモリは確保しない。
    auto mainBuffer      = getBusBuffer(buffer, false, 0);
    const auto keyBuffer = getBusBuffer(buffer, true, 1);
    const int numChannels = mainBuffer.getNumChannels();
    const int numSamples  = mainBuffer.getNumSamples();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    zs::EffectUnit::removeNonFinite(mainBuffer, numChannels, numSamples);
    bypassSwitch.captureInput(mainBuffer, getMainBusNumInputChannels(), bypass.load() > 0.5f);

    // 並べ替えの途中（SLOT_n がまだ全部は変わっていない）なら、前の並びのまま続ける。
    //  読んでいる間に始まることもあるので、読んだ後にもう一度確かめる
    if (! slots.isEditing())
    {
        const auto layout = slots.layout();
        if (! slots.isEditing())
            currentLayout = layout;
    }
    chain.process(mainBuffer, keyBuffer, isNonRealtime(), currentLayout);

    outputGainLinear.setTargetValue(outputGainTarget());
    if (outputGainLinear.isSmoothing() || std::abs(outputGainLinear.getTargetValue() - 1.0f) > 1.0e-6f)
        outputGainLinear.applyGain(mainBuffer, numSamples);
    bypassSwitch.apply(mainBuffer);

    for (int ch = 0; ch < juce::jmin(numChannels, 2); ++ch)
        vuMeters[static_cast<size_t>(ch)].processBlock(mainBuffer.getReadPointer(ch), numSamples);
}

bool ZeroStripAudioProcessor::hasEditor() const { return true; }

juce::AudioProcessorEditor* ZeroStripAudioProcessor::createEditor()
{
    return new ZeroStripAudioProcessorEditor(*this);
}

// 試聴は保存しない。開き直したセッションが、処理した音の代わりに検出信号を出し続けるのを防ぐ
bool ZeroStripAudioProcessor::isSaved(const juce::String& parameterId)
{
    return ! parameterId.endsWith("_SC_LISTEN");
}

void ZeroStripAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    for (int i = state.getNumChildren(); --i >= 0;)
        if (! isSaved(state.getChild(i).getProperty("id").toString()))
            state.removeChild(i, nullptr);
#if ZEROSTRIP_ENABLE_REMOTE
    // スマホリモートのインスタンス ID と「利用者が OFF にした」を子ノード "Remote" に保存する
    remote->saveTo(state);
#endif
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void ZeroStripAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        if (xml->hasTagName(parameters.state.getType()))
        {
            auto state = juce::ValueTree::fromXml(*xml);
#if ZEROSTRIP_ENABLE_REMOTE
            remote->restoreFrom(state);
#endif
            // "Remote" はパラメータではないので APVTS の状態には入れない
            state.removeChild(state.getChildWithName("Remote"), nullptr);
            const zs::SlotEditor::ScopedEdit edit(slots);
            parameters.replaceState(state);
        }
    }
}

void ZeroStripAudioProcessor::updateTrackProperties(const TrackProperties& properties)
{
#if ZEROSTRIP_ENABLE_REMOTE
    // DAW のトラック名と色をスマホの一覧に出す
    remote->setTrackProperties(properties);
#else
    juce::ignoreUnused(properties);
#endif
}

ZeroStripAudioProcessor::RemoteInfo ZeroStripAudioProcessor::getRemoteInfo() const
{
    RemoteInfo info;
#if ZEROSTRIP_ENABLE_REMOTE
    const auto session = remote->info();
    info.available = true;
    info.enabled = session.enabled;
    info.running = session.running;
    info.connected = session.connected;
    info.status = juce::String(session.status);
#endif
    return info;
}

void ZeroStripAudioProcessor::setRemoteEnabled(bool enabled)
{
#if ZEROSTRIP_ENABLE_REMOTE
    remote->setUserEnabled(enabled);
#else
    juce::ignoreUnused(enabled);
#endif
}

#if ZEROSTRIP_ENABLE_REMOTE
juce::VST3ClientExtensions* ZeroStripAudioProcessor::getVST3ClientExtensions()
{
    return remote->vst3ClientExtensions();
}
#endif

bool ZeroStripAudioProcessor::consumeRemoteIdentifyRequest()
{
#if ZEROSTRIP_ENABLE_REMOTE
    return remote->consumeIdentifyRequest();
#else
    return false;
#endif
}

bool ZeroStripAudioProcessor::isRemoteHubRunning() const
{
#if ZEROSTRIP_ENABLE_REMOTE
    return jmremote::JuceRemoteSession::isHubRunning();
#else
    return false;
#endif
}


juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ZeroStripAudioProcessor();
}
