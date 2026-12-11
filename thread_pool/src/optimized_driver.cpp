// Lab 7 optimized benchmark: Lab 6 fused grayscale + Sobel threaded-halo kernel.
#include <opencv2/opencv.hpp>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#include "compare.hpp"
#include "memory_pipelines.hpp"

struct Options {
    std::string input;
    std::string output;
    std::string reference;
    int start_frame = 600;
    int frame_count = 1;
    int passes = 1;
    int threads = 0;
};

static bool parse_options(int argc, char* argv[], Options* options){
    for(int i = 1; i < argc; i++){
        const std::string arg(argv[i]);
        if((arg == "--input" || arg == "--start-frame" || arg == "--frame-count" ||
            arg == "--passes" || arg == "--threads" || arg == "--output" ||
            arg == "--reference") && i + 1 < argc){
            const std::string value(argv[++i]);
            if(arg == "--input"){options->input = value;}
            else if(arg == "--output"){options->output = value;}
            else if(arg == "--reference"){options->reference = value;}
            else {
                try {
                    (arg == "--threads" ? options->threads :
                     (arg == "--start-frame" ? options->start_frame :
                      (arg == "--frame-count" ? options->frame_count : options->passes))) = std::stoi(value);
                } catch(...) { return false; }
            }
        } else { return false; }
    }
    return !options->input.empty() && options->start_frame >= 0 && options->frame_count > 0 &&
           options->passes > 0 && options->threads > 0;
}

static uint64_t checksum(const cv::Mat& image){
    uint64_t hash = 14695981039346656037ULL;
    for(int r = 0; r < image.rows; r++){
        const uint8_t* row = image.ptr<uint8_t>(r);
        for(int c = 0; c < image.cols; c++){ hash = (hash ^ row[c]) * 1099511628211ULL; }
    }
    return hash;
}

static bool load_frame_range(const Options& options, std::vector<cv::Mat>* frames){
    cv::VideoCapture capture(options.input);
    if(!capture.isOpened() || !capture.set(cv::CAP_PROP_POS_FRAMES, options.start_frame)){return false;}

    frames->clear();
    frames->reserve(options.frame_count);
    for(int index = 0; index < options.frame_count; ++index){
        cv::Mat frame;
        if(!capture.read(frame) || frame.type() != CV_8UC3){return false;}
        if(!frames->empty() && frame.size() != frames->front().size()){return false;}
        frames->push_back(frame.clone());
    }
    return true;
}

static bool append_metrics(const Options& options, int actual_threads, double decode_seconds,
                           double elapsed_seconds, uint64_t result){
    const int processed_frames = options.frame_count * options.passes;
    const double fps = processed_frames / elapsed_seconds;
    const double decode_inclusive_seconds = decode_seconds + elapsed_seconds;
    const double decode_inclusive_fps = processed_frames / decode_inclusive_seconds;
    const double ms_per_frame = elapsed_seconds * 1000.0 / processed_frames;
    std::filesystem::create_directories("results");
    const std::filesystem::path metrics_path("results/fps_results.csv");
    const bool needs_header = !std::filesystem::exists(metrics_path) ||
                              std::filesystem::file_size(metrics_path) == 0;
    std::ofstream metrics(metrics_path, std::ios::app);
    if(!metrics){return false;}
    if(needs_header){
        metrics << "configuration,threads,start_frame,frame_count,passes,processed_frames,decode_seconds,kernel_seconds,kernel_ms_per_frame,kernel_fps,decode_plus_kernel_seconds,decode_plus_kernel_fps,checksum\n";
    }
    metrics << std::fixed << std::setprecision(6)
            << "persistent-pool," << actual_threads << ',' << options.start_frame << ','
            << options.frame_count << ',' << options.passes << ',' << processed_frames << ','
            << decode_seconds << ',' << elapsed_seconds << ',' << ms_per_frame << ',' << fps << ','
            << decode_inclusive_seconds << ',' << decode_inclusive_fps << ',' << result << '\n';
    return true;
}

int main(int argc, char* argv[]){
    Options options;
    if(!parse_options(argc, argv, &options)){
        std::cerr << "Usage: " << argv[0] << " --input <video> --threads <positive-int> "
                  << "--start-frame <nonnegative-int> --frame-count <positive-int> "
                  << "--passes <positive-int> [--output <image.png>]\n";
        return 1;
    }
    std::vector<cv::Mat> frames;
    const auto decode_start_time = std::chrono::steady_clock::now();
    if(!load_frame_range(options, &frames)){
        std::cerr << "Error: could not preload the requested BGR frame range from " << options.input << "\n";
        return 1;
    }
    const double decode_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - decode_start_time).count();
    cv::Mat sobel(frames.front().rows, frames.front().cols, CV_8UC1);
    SobelWorkerPool worker_pool(frames.front().rows, frames.front().cols, options.threads);
    if(!worker_pool.valid()){
        std::cerr << "Error: could not create persistent worker pool\n";
        return 1;
    }

    // Measured region: fused grayscale + Sobel work and pool dispatch only. Video decoding,
    // range loading, pool construction, output, and checksum remain outside the repeated loop.
    const auto start_time = std::chrono::steady_clock::now();
    for(int pass = 0; pass < options.passes; ++pass){
        for(cv::Mat& rgb : frames){
            if(!worker_pool.process(&rgb, &sobel)){ return 1; }
        }
    }
    const double elapsed_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count();
    const uint64_t result = checksum(sobel);
    if(!append_metrics(options, worker_pool.worker_count(), decode_seconds, elapsed_seconds, result)){
        std::cerr << "Error: could not append results/fps_results.csv\n";
        return 1;
    }
    if(!options.output.empty() && !cv::imwrite(options.output, sobel)){
        std::cerr << "Error: could not write " << options.output << "\n";
        return 1;
    }
    std::cout << "configuration=persistent-pool threads=" << worker_pool.worker_count()
              << " start_frame=" << options.start_frame << " frame_count=" << options.frame_count
              << " passes=" << options.passes << " processed_frames=" << options.frame_count * options.passes
              << " checksum=" << result << " size=" << frames.front().cols << "x" << frames.front().rows
              << " elapsed_seconds=" << elapsed_seconds
              << " kernel_fps=" << (options.frame_count * options.passes) / elapsed_seconds
              << " decode_seconds=" << decode_seconds
              << " decode_plus_kernel_fps=" << (options.frame_count * options.passes) /
                     (decode_seconds + elapsed_seconds) << "\n";
    if(!options.reference.empty()){
        cv::Mat reference = cv::imread(options.reference, cv::IMREAD_GRAYSCALE);
        ImageDiff diff = compare_images(&reference, &sobel);
        std::cout << "correctness max_pixel_difference=" << diff.max_abs_diff
                  << " differing_pixels=" << diff.differing_pixels
                  << " pass=" << (diff.identical ? "yes" : "no") << "\n";
        return diff.identical ? 0 : 1;
    }
    return 0;
}
