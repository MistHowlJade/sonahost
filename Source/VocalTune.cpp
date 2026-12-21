#include "VocalTune.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace
{
// 44.1/48kHz 下的基准参数；采样率更高时按比例放大，保持时间窗不变。
constexpr int baseFrameSize = 2048;
constexpr int baseHopSize = 512;
constexpr int baseGrainSize = 2048;
constexpr double minF0 = 65.0;
constexpr double maxF0 = 1000.0;

// 迭代式 radix-2 FFT（原地）。inverse 时带 1/N 缩放，
// 因此 IFFT(|FFT(x)|^2) 直接给出自相关 sum(x[j]*x[j+tau])。
void fftInPlace (std::vector<std::complex<float>>& data, bool inverse)
{
    const int n = (int) data.size();
    for (int i = 1, j = 0; i < n; ++i)
    {
        int bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (data[(size_t) i], data[(size_t) j]);
    }
    for (int len = 2; len <= n; len <<= 1)
    {
        const double angle = 2.0 * juce::MathConstants<double>::pi / (double) len
                           * (inverse ? 1.0 : -1.0);
        const std::complex<float> wlen ((float) std::cos (angle),
                                        (float) std::sin (angle));
        for (int i = 0; i < n; i += len)
        {
            std::complex<float> w (1.0f, 0.0f);
            for (int j = 0; j < len / 2; ++j)
            {
                const auto u = data[(size_t) (i + j)];
                const auto v = data[(size_t) (i + j + len / 2)] * w;
                data[(size_t) (i + j)] = u + v;
                data[(size_t) (i + j + len / 2)] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse)
    {
        const float scale = 1.0f / (float) n;
        for (auto& v : data)
            v *= scale;
    }
}

double medianOf (std::vector<double> values)
{
    if (values.empty())
        return 0.0;
    const size_t mid = values.size() / 2;
    std::nth_element (values.begin(), values.begin() + (std::ptrdiff_t) mid,
                      values.end());
    if (values.size() % 2 == 1)
        return values[mid];
    const double upper = values[mid];
    const double lower = *std::max_element (values.begin(),
                                            values.begin() + (std::ptrdiff_t) mid);
    return 0.5 * (lower + upper);
}

bool pitchClassInScale (int pitchClass, int root, bool minorScale)
{
    static const int majorIntervals[] = { 0, 2, 4, 5, 7, 9, 11 };
    static const int minorIntervals[] = { 0, 2, 3, 5, 7, 8, 10 };
    const int relative = ((pitchClass - root) % 12 + 12) % 12;
    const int* intervals = minorScale ? minorIntervals : majorIntervals;
    for (int i = 0; i < 7; ++i)
        if (intervals[i] == relative)
            return true;
    return false;
}

// 距 midiFloat 最近的调内音（整数 MIDI 号）
int nearestScaleNote (double midiFloat, int root, bool minorScale)
{
    const int centre = (int) std::round (midiFloat);
    int best = centre;
    double bestDistance = 1.0e9;
    for (int candidate = centre - 3; candidate <= centre + 3; ++candidate)
    {
        if (! pitchClassInScale (((candidate % 12) + 12) % 12, root, minorScale))
            continue;
        const double distance = std::abs (midiFloat - (double) candidate);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = candidate;
        }
    }
    return best;
}

inline float sampleInterpolated (const float* data, int numSamples, double position)
{
    if (position < 0.0 || position > (double) (numSamples - 1))
        return 0.0f;
    const int index = (int) position;
    const float frac = (float) (position - (double) index);
    const float a = data[index];
    const float b = (index + 1 < numSamples) ? data[index + 1] : a;
    return a + (b - a) * frac;
}
} // namespace

namespace VocalTune
{

Result processFile (const juce::File& input, const juce::File& output,
                    int keyRootPitchClass, bool minorScale, float strength)
{
    Result result;
    const int root = ((keyRootPitchClass % 12) + 12) % 12;
    const float safeStrength = juce::jlimit (0.0f, 1.0f, strength);

    if (! input.existsAsFile())
    {
        result.error = juce::String::fromUTF8 ("输入文件不存在：")
                     + input.getFullPathName();
        return result;
    }

    // ---- 读入 ----
    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (input));
    if (reader == nullptr)
    {
        result.error = juce::String::fromUTF8 ("无法读取音频文件（格式不支持或文件损坏）：")
                     + input.getFileName();
        return result;
    }

    const double sampleRate = reader->sampleRate;
    const int numChannels = juce::jmax (1, (int) reader->numChannels);
    const juce::int64 totalSamples64 = reader->lengthInSamples;
    if (sampleRate <= 0.0 || totalSamples64 <= 0)
    {
        result.error = juce::String::fromUTF8 ("音频文件为空或采样率无效");
        return result;
    }
    if ((double) totalSamples64 > sampleRate * 15.0 * 60.0)
    {
        result.error = juce::String::fromUTF8 ("文件太长（超过 15 分钟），请分段修音");
        return result;
    }
    const int numSamples = (int) totalSamples64;

    juce::AudioBuffer<float> inputBuffer (numChannels, numSamples);
    if (! reader->read (&inputBuffer, 0, numSamples, 0, true, true))
    {
        result.error = juce::String::fromUTF8 ("读取音频数据失败：") + input.getFileName();
        return result;
    }
    reader.reset();

    // 单声道化（分析与 WSOLA 偏移搜索用）
    std::vector<float> mono ((size_t) numSamples, 0.0f);
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const float* data = inputBuffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
            mono[(size_t) i] += data[i] / (float) numChannels;
    }

    double globalEnergy = 0.0;
    for (float v : mono)
        globalEnergy += (double) v * (double) v;
    const double globalRms = std::sqrt (globalEnergy / (double) numSamples);
    const double rmsGate = juce::jmax (0.002, globalRms * 0.08);

    // ---- 基频检测（YIN 式） ----
    const int scaleFactor = sampleRate > 56000.0 ? 2 : 1;
    const int frameSize = baseFrameSize * scaleFactor;
    const int hopSize = baseHopSize * scaleFactor;
    const int grainSize = baseGrainSize * scaleFactor;
    const int numFrames = numSamples >= frameSize
        ? 1 + (numSamples - frameSize) / hopSize
        : 1;

    int fftSize = 1;
    while (fftSize < frameSize * 2)
        fftSize <<= 1;

    const int tauMin = juce::jmax (2, (int) std::floor (sampleRate / maxF0));
    const int tauMax = juce::jmin (frameSize - 2,
                                   (int) std::ceil (sampleRate / minF0));

    std::vector<double> frameF0 ((size_t) numFrames, 0.0); // 0 = 无声帧
    std::vector<std::complex<float>> fftBuffer ((size_t) fftSize);
    std::vector<double> prefixEnergy ((size_t) frameSize + 1);
    std::vector<double> cmnd ((size_t) tauMax + 2);

    for (int frame = 0; frame < numFrames; ++frame)
    {
        const int start = frame * hopSize;
        double mean = 0.0;
        for (int i = 0; i < frameSize; ++i)
        {
            const int index = start + i;
            mean += index < numSamples ? (double) mono[(size_t) index] : 0.0;
        }
        mean /= (double) frameSize;

        double energy = 0.0;
        prefixEnergy[0] = 0.0;
        for (int i = 0; i < frameSize; ++i)
        {
            const int index = start + i;
            const double v = (index < numSamples ? (double) mono[(size_t) index] : 0.0)
                           - mean;
            energy += v * v;
            prefixEnergy[(size_t) i + 1] = energy;
            fftBuffer[(size_t) i] = { (float) v, 0.0f };
        }
        for (int i = frameSize; i < fftSize; ++i)
            fftBuffer[(size_t) i] = { 0.0f, 0.0f };

        const double rms = std::sqrt (energy / (double) frameSize);
        if (rms < rmsGate || tauMax <= tauMin)
            continue;

        // 自相关：IFFT(|FFT(x)|^2)
        fftInPlace (fftBuffer, false);
        for (auto& v : fftBuffer)
            v = { std::norm (v), 0.0f };
        fftInPlace (fftBuffer, true);

        // 差分函数 d(tau) = E1 + E2 - 2r(tau)，再做累积均值归一化
        cmnd[0] = 1.0;
        double runningSum = 0.0;
        for (int tau = 1; tau <= tauMax + 1; ++tau)
        {
            const int t = juce::jmin (tau, frameSize - 1);
            const double e1 = prefixEnergy[(size_t) (frameSize - t)];
            const double e2 = prefixEnergy[(size_t) frameSize]
                            - prefixEnergy[(size_t) t];
            const double d = juce::jmax (0.0,
                e1 + e2 - 2.0 * (double) fftBuffer[(size_t) t].real());
            runningSum += d;
            cmnd[(size_t) tau] = runningSum > 0.0
                ? d * (double) tau / runningSum
                : 1.0;
        }

        // 首个低于阈值的谷底（YIN 的绝对阈值法），没有则取全局最小
        constexpr double threshold = 0.15;
        int bestTau = -1;
        for (int tau = tauMin; tau <= tauMax; ++tau)
        {
            if (cmnd[(size_t) tau] < threshold)
            {
                while (tau + 1 <= tauMax
                       && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau])
                    ++tau;
                bestTau = tau;
                break;
            }
        }
        if (bestTau < 0)
        {
            double bestValue = 1.0e9;
            for (int tau = tauMin; tau <= tauMax; ++tau)
            {
                if (cmnd[(size_t) tau] < bestValue)
                {
                    bestValue = cmnd[(size_t) tau];
                    bestTau = tau;
                }
            }
            if (bestValue > 0.35)
                continue; // 置信度太低，按无声处理
        }

        // 抛物线插值细化周期
        double refinedTau = (double) bestTau;
        if (bestTau > tauMin && bestTau < tauMax)
        {
            const double a = cmnd[(size_t) bestTau - 1];
            const double b = cmnd[(size_t) bestTau];
            const double c = cmnd[(size_t) bestTau + 1];
            const double denominator = a - 2.0 * b + c;
            if (std::abs (denominator) > 1.0e-12)
                refinedTau += 0.5 * (a - c) / denominator;
        }
        const double f0 = sampleRate / refinedTau;
        if (f0 >= minF0 * 0.92 && f0 <= maxF0 * 1.08)
            frameF0[(size_t) frame] = f0;
    }

    // 中值滤波去野点（倍频/半频误检）
    {
        const auto original = frameF0;
        for (int frame = 0; frame < numFrames; ++frame)
        {
            if (original[(size_t) frame] <= 0.0)
                continue;
            std::vector<double> neighbours;
            for (int k = frame - 2; k <= frame + 2; ++k)
                if (k >= 0 && k < numFrames && original[(size_t) k] > 0.0)
                    neighbours.push_back (original[(size_t) k]);
            if (neighbours.size() >= 3)
            {
                const double med = medianOf (neighbours);
                const double cents = std::abs (1200.0 * std::log2 (
                    original[(size_t) frame] / med));
                if (cents > 600.0)
                    frameF0[(size_t) frame] = med;
            }
        }
    }

    // ---- 目标比例曲线 ----
    std::vector<double> logRatio ((size_t) numFrames, 0.0);
    std::vector<double> deviationsBefore;
    std::vector<double> deviationsAfter;
    int voicedFrames = 0;
    for (int frame = 0; frame < numFrames; ++frame)
    {
        const double f0 = frameF0[(size_t) frame];
        if (f0 <= 0.0)
            continue;
        ++voicedFrames;
        const double midiFloat = 69.0 + 12.0 * std::log2 (f0 / 440.0);
        const int target = nearestScaleNote (midiFloat, root, minorScale);
        const double deviationCents = (midiFloat - (double) target) * 100.0;
        const double shiftCents = juce::jlimit (-200.0, 200.0,
            -deviationCents * (double) safeStrength);
        logRatio[(size_t) frame] = shiftCents / 1200.0 * 0.6931471805599453; // ln(2)
        deviationsBefore.push_back (std::abs (deviationCents));
        deviationsAfter.push_back (std::abs (deviationCents + shiftCents));
    }
    result.voicedFrames = voicedFrames;
    result.medianDeviationCentsBefore = medianOf (deviationsBefore);
    result.medianDeviationCentsAfter = medianOf (deviationsAfter);

    // 比例曲线平滑（5 帧滑动平均），避免帧间跳变与有声/无声边界咔哒声
    {
        const auto original = logRatio;
        for (int frame = 0; frame < numFrames; ++frame)
        {
            double sum = 0.0;
            int count = 0;
            for (int k = frame - 2; k <= frame + 2; ++k)
            {
                if (k < 0 || k >= numFrames)
                    continue;
                sum += original[(size_t) k];
                ++count;
            }
            logRatio[(size_t) frame] = count > 0 ? sum / (double) count : 0.0;
        }
    }

    auto ratioAtSample = [&] (double samplePosition) -> double
    {
        // 帧中心位于 start + frameSize/2
        const double frameFloat = (samplePosition - (double) frameSize * 0.5)
                                / (double) hopSize;
        const int index = (int) std::floor (frameFloat);
        const double frac = frameFloat - (double) index;
        const int i0 = juce::jlimit (0, numFrames - 1, index);
        const int i1 = juce::jlimit (0, numFrames - 1, index + 1);
        const double value = logRatio[(size_t) i0] * (1.0 - frac)
                           + logRatio[(size_t) i1] * frac;
        return std::exp (value);
    };

    // ---- WSOLA 式粒度拼接移调（保时长） ----
    juce::AudioBuffer<float> outputBuffer (numChannels, numSamples);
    outputBuffer.clear();
    std::vector<float> monoOut ((size_t) numSamples, 0.0f);
    std::vector<float> weight ((size_t) numSamples, 0.0f);
    std::vector<float> window ((size_t) grainSize);
    for (int i = 0; i < grainSize; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (
            2.0f * juce::MathConstants<float>::pi * (float) i / (float) grainSize);

    const int searchRange = 256 * scaleFactor;
    const int overlapCompare = juce::jmin (grainSize - hopSize, 512 * scaleFactor);
    std::vector<float> existing ((size_t) overlapCompare);

    for (int outPos = 0; outPos < numSamples; outPos += hopSize)
    {
        const double centre = (double) outPos + (double) grainSize * 0.5;
        const double ratio = ratioAtSample (centre);
        const double inStart = centre - (double) grainSize * ratio * 0.5;

        // 在已合成波形上找相关性最高的拼接偏移（比例为 1 时偏移 0 原样通过）
        int bestOffset = 0;
        if (std::abs (ratio - 1.0) > 0.0005 && outPos > 0)
        {
            double existingEnergy = 0.0;
            for (int i = 0; i < overlapCompare; ++i)
            {
                const int index = outPos + i;
                float value = 0.0f;
                if (index < numSamples && weight[(size_t) index] > 0.05f)
                    value = monoOut[(size_t) index] / weight[(size_t) index];
                existing[(size_t) i] = value;
                existingEnergy += (double) value * (double) value;
            }
            if (existingEnergy > 1.0e-9)
            {
                double bestCorrelation = -2.0;
                for (int offset = -searchRange; offset <= searchRange; offset += 4)
                {
                    double cross = 0.0;
                    double candidateEnergy = 0.0;
                    const double candidateStart = inStart + (double) offset;
                    for (int i = 0; i < overlapCompare; ++i)
                    {
                        const float candidate = sampleInterpolated (
                            mono.data(), numSamples,
                            candidateStart + (double) i * ratio);
                        cross += (double) candidate * (double) existing[(size_t) i];
                        candidateEnergy += (double) candidate * (double) candidate;
                    }
                    if (candidateEnergy <= 1.0e-9)
                        continue;
                    const double correlation = cross
                        / std::sqrt (candidateEnergy * existingEnergy);
                    if (correlation > bestCorrelation)
                    {
                        bestCorrelation = correlation;
                        bestOffset = offset;
                    }
                }
            }
        }

        const double grainStart = inStart + (double) bestOffset;
        const int grainLength = juce::jmin (grainSize, numSamples - outPos);
        for (int i = 0; i < grainLength; ++i)
        {
            const int outIndex = outPos + i;
            const float w = window[(size_t) i];
            const double sourcePosition = grainStart + (double) i * ratio;
            monoOut[(size_t) outIndex] += w * sampleInterpolated (
                mono.data(), numSamples, sourcePosition);
            weight[(size_t) outIndex] += w;
            for (int ch = 0; ch < numChannels; ++ch)
                outputBuffer.addSample (ch, outIndex,
                    w * sampleInterpolated (inputBuffer.getReadPointer (ch),
                                            numSamples, sourcePosition));
        }
    }

    // 窗权重归一化；权重过小处（首尾）直接用原声，并与原声交叉淡化防咔哒
    const int fadeLength = juce::jmin (grainSize / 2, numSamples / 2);
    for (int ch = 0; ch < numChannels; ++ch)
    {
        float* out = outputBuffer.getWritePointer (ch);
        const float* in = inputBuffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            float value = weight[(size_t) i] > 1.0e-4f
                ? out[i] / weight[(size_t) i]
                : in[i];
            if (fadeLength > 0 && i < fadeLength)
            {
                const float t = (float) i / (float) fadeLength;
                value = in[i] * (1.0f - t) + value * t;
            }
            else if (fadeLength > 0 && i >= numSamples - fadeLength)
            {
                const float t = (float) (numSamples - 1 - i) / (float) fadeLength;
                value = in[i] * (1.0f - t) + value * t;
            }
            out[i] = value;
        }
    }

    const float peak = outputBuffer.getMagnitude (0, numSamples);
    if (peak > 0.99f)
        outputBuffer.applyGain (0.99f / peak);

    // ---- 写出 WAV 16bit ----
    output.getParentDirectory().createDirectory();
    output.deleteFile();
    std::unique_ptr<juce::OutputStream> stream =
        std::make_unique<juce::FileOutputStream> (output);
    if (dynamic_cast<juce::FileOutputStream*> (stream.get())->failedToOpen())
    {
        result.error = juce::String::fromUTF8 ("无法创建输出文件：")
                     + output.getFullPathName();
        return result;
    }

    juce::WavAudioFormat wavFormat;
    auto writer = wavFormat.createWriterFor (stream,
        juce::AudioFormatWriterOptions {}
            .withSampleRate (sampleRate)
            .withNumChannels (numChannels)
            .withBitsPerSample (16));
    if (writer == nullptr
        || ! writer->writeFromAudioSampleBuffer (outputBuffer, 0, numSamples))
    {
        result.error = juce::String::fromUTF8 ("写出 WAV 失败：")
                     + output.getFullPathName();
        return result;
    }
    writer.reset(); // 刷盘并写好 WAV 头

    result.ok = true;
    return result;
}

} // namespace VocalTune
