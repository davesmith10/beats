#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <iomanip>
#include <essentia/essentia.h>
#include <essentia/algorithmfactory.h>
#include <essentia/utils/tnt/tnt.h>   // for TNT::Array2D<Real> required by SBic

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <audio_file> [-o <output.yaml>]" << std::endl;
        return 1;
    }

    std::string filename;
    std::string outfile;
    double cpw = 1.5;

    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "-o" && i + 1 < argc) {
            outfile = argv[++i];
        } else if (std::string(argv[i]) == "-cpw" && i + 1 < argc) {
            cpw = std::stod(argv[++i]);
        } else {
            filename = argv[i];
        }
    }

    if (filename.empty()) {
        std::cerr << "Usage: " << argv[0] << " <audio_file> [-o <output.yaml>] [-cpw <value>]" << std::endl;
        return 1;
    }

    essentia::init();

    essentia::standard::AlgorithmFactory& factory =
        essentia::standard::AlgorithmFactory::instance();

    // Load audio — RhythmExtractor2013 requires 44100 Hz
    essentia::standard::Algorithm* loader = factory.create(
        "MonoLoader",
        "filename", filename,
        "sampleRate", 44100.f
    );

    std::vector<essentia::Real> audio;
    loader->output("audio").set(audio);
    loader->compute();
    delete loader;

    // Beat detection
    essentia::standard::Algorithm* rhythm = factory.create(
        "RhythmExtractor2013",
        "method", "multifeature"
    );

    essentia::Real bpm, confidence;
    std::vector<essentia::Real> ticks, estimates, bpmIntervals;

    rhythm->input("signal").set(audio);
    rhythm->output("bpm").set(bpm);
    rhythm->output("ticks").set(ticks);
    rhythm->output("confidence").set(confidence);
    rhythm->output("estimates").set(estimates);
    rhythm->output("bpmIntervals").set(bpmIntervals);

    rhythm->compute();
    delete rhythm;

    // --- Feature extraction for SBic ---
    const int frameSize = 1024;
    const int hopSize   = 512;
    const int nCoeffs   = 13;

    essentia::standard::Algorithm* frameCutter = factory.create("FrameCutter",
        "frameSize", frameSize, "hopSize", hopSize, "startFromZero", true);
    essentia::standard::Algorithm* windowing = factory.create("Windowing",
        "type", std::string("hamming"));
    essentia::standard::Algorithm* spectrum  = factory.create("Spectrum");
    essentia::standard::Algorithm* mfccAlgo = factory.create("MFCC",
        "numberCoefficients", nCoeffs,
        "inputSize", frameSize / 2 + 1);

    std::vector<essentia::Real> frame, wFrame, spec, mfccBands, mfccCoeffs;

    frameCutter->input("signal").set(audio);
    frameCutter->output("frame").set(frame);
    windowing->input("frame").set(frame);
    windowing->output("frame").set(wFrame);
    spectrum->input("frame").set(wFrame);
    spectrum->output("spectrum").set(spec);
    mfccAlgo->input("spectrum").set(spec);
    mfccAlgo->output("bands").set(mfccBands);
    mfccAlgo->output("mfcc").set(mfccCoeffs);

    std::vector<std::vector<essentia::Real>> allMfcc;
    while (true) {
        frameCutter->compute();
        if (frame.empty()) break;
        windowing->compute();
        spectrum->compute();
        mfccAlgo->compute();
        allMfcc.push_back(mfccCoeffs);
    }
    delete frameCutter; delete windowing; delete spectrum; delete mfccAlgo;

    // Build TNT::Array2D<Real> — rows=features, cols=frames
    int nFrames   = (int)allMfcc.size();
    int nFeatures = nCoeffs;
    TNT::Array2D<essentia::Real> featMatrix(nFeatures, nFrames);
    for (int f = 0; f < nFrames; ++f)
        for (int k = 0; k < nFeatures; ++k)
            featMatrix[k][f] = allMfcc[f][k];

    // --- Run SBic ---
    essentia::standard::Algorithm* sbic = factory.create("SBic", "cpw", (essentia::Real)cpw);
    std::vector<essentia::Real> segmentation;
    sbic->input("features").set(featMatrix);
    sbic->output("segmentation").set(segmentation);
    sbic->compute();
    delete sbic;

    essentia::shutdown();

    // Set up output stream
    std::ostream* out = &std::cout;
    std::ofstream fout;
    if (!outfile.empty()) {
        fout.open(outfile);
        if (!fout.is_open()) {
            std::cerr << "Error: cannot open output file: " << outfile << std::endl;
            return 1;
        }
        out = &fout;
    }

    // Emit YAML
    // bpmIntervals[i] maps to beat i+1 (Essentia convention):
    //   ticks[0] -> bpm_interval 0s (no predecessor)
    //   ticks[i] -> bpmIntervals[i-1]
    *out << std::fixed << std::setprecision(6);
    *out << "---\n\n";
    *out << "audio:\n";
    *out << "  track_name: " << filename << "\n";
    *out << "  bpm:        " << bpm << "\n";
    *out << "  confidence: " << confidence << "\n";
    *out << "  count:      " << ticks.size() << "\n";
    *out << "  beats:\n";

    for (size_t i = 0; i < ticks.size(); ++i) {
        *out << "    - beat:\n";
        *out << "        count: " << i << "\n";
        *out << "        tick: " << ticks[i] << "s\n";
        if (i == 0) {
            *out << "        bpm_interval: 0s\n";
        } else {
            *out << "        bpm_interval: " << bpmIntervals[i - 1] << "s\n";
        }
    }

    // End section: song duration and gap from last beat
    double duration = static_cast<double>(audio.size()) / 44100.0;
    double from_last = ticks.empty() ? duration : duration - static_cast<double>(ticks.back());

    *out << "  beats_end:\n";
    *out << "    duration:   " << duration  << "s\n";
    *out << "    from_last:  " << from_last << "s\n";

    // SBic segmentation
    *out << "  sbic:\n";
    *out << "    frame_count: " << segmentation.size() << "\n";
    *out << "    frames:\n";
    for (size_t i = 0; i < segmentation.size(); ++i) {
        double t = segmentation[i] * hopSize / 44100.0;
        *out << "      - frame:\n";
        *out << "          index: " << (int)segmentation[i] << "\n";
        *out << "          time:  " << t << "s\n";
    }

    return 0;
}
