// Sequential-video driver for the persistent grayscale + Sobel worker pool.
#include <opencv2/opencv.hpp>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>

#include "compare.hpp"
#include "memory_pipelines.hpp"

namespace {

struct Options {
    std::string input;
    std::string output;
    std::string reference;
    std::string live_metrics = "results/live_persistent_pool.txt";
    int threads = 0;
    int max_frames = 0;          // Zero means process through end-of-video.
    int metrics_interval = 60;   // Rewrite live metrics every N processed frames.
};

volatile std::sig_atomic_t stop_requested = 0;

struct ComparisonMetrics {
    std::string configuration;
    int processed_frames = 0;
    double kernel_fps = 0.0;
    double decode_plus_kernel_fps = 0.0;
    bool valid = false;
};

/** Records Ctrl-C/termination requests so the frame loop can end cleanly. */
void request_stop(int) {
    stop_requested = 1;
}

/** Parses command-line settings for the sequential video-processing run. */
bool parse_options(int argc, char* argv[], Options* options) {
    for(int index = 1; index < argc; ++index) {
        const std::string argument(argv[index]);
        if((argument == "--input" || argument == "--threads" || argument == "--max-frames" ||
            argument == "--metrics-interval" || argument == "--live-metrics" ||
            argument == "--output" || argument == "--reference") && index + 1 < argc) {
            const std::string value(argv[++index]);
            if(argument == "--input") { options->input = value; }
            else if(argument == "--output") { options->output = value; }
            else if(argument == "--reference") { options->reference = value; }
            else if(argument == "--live-metrics") { options->live_metrics = value; }
            else {
                try {
                    (argument == "--threads" ? options->threads :
                     (argument == "--max-frames" ? options->max_frames : options->metrics_interval)) =
                        std::stoi(value);
                } catch(...) { return false; }
            }
        } else {
            return false;
        }
    }
    return !options->input.empty() && options->threads > 0 && options->max_frames >= 0 &&
           options->metrics_interval > 0 && !options->live_metrics.empty();
}

/** Computes the required 64-bit FNV-1a checksum for a CV_8UC1 Sobel image. */
uint64_t checksum(const cv::Mat& image) {
    uint64_t hash = 14695981039346656037ULL;
    for(int row = 0; row < image.rows; ++row) {
        const uint8_t* pixels = image.ptr<uint8_t>(row);
        for(int column = 0; column < image.cols; ++column) {
            hash = (hash ^ pixels[column]) * 1099511628211ULL;
        }
    }
    return hash;
}

/** Reads the most recent live FPS values written by the other implementation. */
ComparisonMetrics read_live_metrics(const std::filesystem::path& path) {
    ComparisonMetrics metrics;
    std::ifstream input(path);
    std::string line;
    while(std::getline(input, line)) {
        const size_t delimiter = line.find('=');
        if(delimiter == std::string::npos) { continue; }
        const std::string key = line.substr(0, delimiter);
        const std::string value = line.substr(delimiter + 1);
        try {
            if(key == "configuration") { metrics.configuration = value; }
            else if(key == "processed_frames") { metrics.processed_frames = std::stoi(value); }
            else if(key == "kernel_fps") { metrics.kernel_fps = std::stod(value); }
            else if(key == "decode_plus_kernel_fps") { metrics.decode_plus_kernel_fps = std::stod(value); }
        } catch(...) {
            return ComparisonMetrics{};
        }
    }
    metrics.valid = !metrics.configuration.empty() && metrics.processed_frames > 0 &&
                    metrics.kernel_fps > 0.0 && metrics.decode_plus_kernel_fps > 0.0;
    return metrics;
}

/** Writes speedup ratios against the latest completed or in-progress run of the counterpart. */
void write_relative_speedup(std::ostream& output, double kernel_fps,
                            double decode_plus_kernel_fps,
                            const std::filesystem::path& counterpart_path) {
    const ComparisonMetrics counterpart = read_live_metrics(counterpart_path);
    if(!counterpart.valid) {
        output << "relative_speedup_status=counterpart_unavailable\n";
        return;
    }
    output << "relative_to_configuration=" << counterpart.configuration << '\n'
           << "relative_to_processed_frames=" << counterpart.processed_frames << '\n'
           << "kernel_speedup_vs_latest_run=" << kernel_fps / counterpart.kernel_fps << '\n'
           << "decode_plus_kernel_speedup_vs_latest_run="
           << decode_plus_kernel_fps / counterpart.decode_plus_kernel_fps << '\n';
}

/** Rewrites the live status file with running or final sequential-video measurements. */
bool write_live_metrics(const Options& options, int worker_count, int processed_frames,
                        double decode_seconds, double kernel_seconds, const char* status) {
    std::filesystem::path path(options.live_metrics);
    if(path.has_parent_path()) { std::filesystem::create_directories(path.parent_path()); }
    std::ofstream metrics(path, std::ios::trunc);
    if(!metrics) { return false; }

    const double kernel_fps = kernel_seconds > 0.0 ? processed_frames / kernel_seconds : 0.0;
    const double total_seconds = decode_seconds + kernel_seconds;
    const double decode_plus_kernel_fps = total_seconds > 0.0 ? processed_frames / total_seconds : 0.0;
    metrics << std::fixed << std::setprecision(6)
            << "status=" << status << '\n'
            << "configuration=persistent-pool\n"
            << "threads=" << worker_count << '\n'
            << "processed_frames=" << processed_frames << '\n'
            << "decode_seconds=" << decode_seconds << '\n'
            << "kernel_seconds=" << kernel_seconds << '\n'
            << "kernel_fps=" << kernel_fps << '\n'
            << "decode_plus_kernel_seconds=" << total_seconds << '\n'
            << "decode_plus_kernel_fps=" << decode_plus_kernel_fps << '\n';
    write_relative_speedup(metrics, kernel_fps, decode_plus_kernel_fps,
                           "results/live_original.txt");
    return true;
}

/** Appends final run statistics to the historical CSV after processing stops. */
bool append_final_metrics(int worker_count, int processed_frames, double decode_seconds,
                          double kernel_seconds, uint64_t result) {
    std::filesystem::create_directories("results");
    const std::filesystem::path path("results/fps_results.csv");
    const bool needs_header = !std::filesystem::exists(path) || std::filesystem::file_size(path) == 0;
    std::ofstream metrics(path, std::ios::app);
    if(!metrics) { return false; }
    if(needs_header) {
        metrics << "configuration,threads,processed_frames,decode_seconds,kernel_seconds,kernel_ms_per_frame,kernel_fps,decode_plus_kernel_seconds,decode_plus_kernel_fps,checksum\n";
    }
    const double kernel_ms = kernel_seconds > 0.0 ? kernel_seconds * 1000.0 / processed_frames : 0.0;
    const double kernel_fps = kernel_seconds > 0.0 ? processed_frames / kernel_seconds : 0.0;
    const double total_seconds = decode_seconds + kernel_seconds;
    const double total_fps = total_seconds > 0.0 ? processed_frames / total_seconds : 0.0;
    metrics << std::fixed << std::setprecision(6)
            << "persistent-pool," << worker_count << ',' << processed_frames << ','
            << decode_seconds << ',' << kernel_seconds << ',' << kernel_ms << ',' << kernel_fps << ','
            << total_seconds << ',' << total_fps << ',' << result << '\n';
    return true;
}

}  // namespace

/** Decodes frames from the beginning of the video and processes them until stopped or exhausted. */
int main(int argc, char* argv[]) {
    Options options;
    if(!parse_options(argc, argv, &options)) {
        std::cerr << "Usage: " << argv[0] << " --input <video> --threads <positive-int> "
                  << "[--max-frames <nonnegative-int>] [--metrics-interval <positive-int>] "
                  << "[--live-metrics <path>] [--output <image.png>] [--reference <image.png>]\n";
        return 1;
    }
    std::signal(SIGINT, request_stop);
    std::signal(SIGTERM, request_stop);

    cv::VideoCapture capture(options.input);
    if(!capture.isOpened()) {
        std::cerr << "Error: could not open " << options.input << "\n";
        return 1;
    }

    cv::Mat rgb;
    cv::Mat sobel;
    std::unique_ptr<SobelWorkerPool> worker_pool;
    int processed_frames = 0;
    double decode_seconds = 0.0;
    double kernel_seconds = 0.0;

    while(!stop_requested && (options.max_frames == 0 || processed_frames < options.max_frames)) {
        const auto decode_start = std::chrono::steady_clock::now();
        if(!capture.read(rgb)) { break; }
        decode_seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - decode_start).count();
        if(rgb.type() != CV_8UC3) {
            std::cerr << "Error: decoded frame is not CV_8UC3\n";
            return 1;
        }
        if(!worker_pool) {
            sobel.create(rgb.rows, rgb.cols, CV_8UC1);
            worker_pool = std::make_unique<SobelWorkerPool>(rgb.rows, rgb.cols, options.threads);
            if(!worker_pool->valid()) {
                std::cerr << "Error: could not create persistent worker pool\n";
                return 1;
            }
        }
        if(rgb.rows != sobel.rows || rgb.cols != sobel.cols) {
            std::cerr << "Error: video frame dimensions changed during processing\n";
            return 1;
        }

        const auto kernel_start = std::chrono::steady_clock::now();
        if(!worker_pool->process(&rgb, &sobel)) { return 1; }
        kernel_seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - kernel_start).count();
        ++processed_frames;

        if(processed_frames % options.metrics_interval == 0 &&
           !write_live_metrics(options, worker_pool->worker_count(), processed_frames,
                               decode_seconds, kernel_seconds, "running")) {
            std::cerr << "Error: could not update " << options.live_metrics << "\n";
            return 1;
        }
    }

    if(processed_frames == 0) {
        std::cerr << "Error: video contained no readable frames\n";
        return 1;
    }
    const char* status = stop_requested ? "stopped" : "completed";
    const uint64_t result = checksum(sobel);
    if(!write_live_metrics(options, worker_pool->worker_count(), processed_frames,
                           decode_seconds, kernel_seconds, status) ||
       !append_final_metrics(worker_pool->worker_count(), processed_frames, decode_seconds,
                             kernel_seconds, result)) {
        std::cerr << "Error: could not write final metrics\n";
        return 1;
    }
    if(!options.output.empty() && !cv::imwrite(options.output, sobel)) {
        std::cerr << "Error: could not write " << options.output << "\n";
        return 1;
    }
    std::cout << "configuration=persistent-pool threads=" << worker_pool->worker_count()
              << " processed_frames=" << processed_frames << " checksum=" << result
              << " status=" << status << " kernel_fps=" << processed_frames / kernel_seconds
              << " decode_plus_kernel_fps=" << processed_frames / (decode_seconds + kernel_seconds)
              << " live_metrics=" << options.live_metrics << "\n";
    if(!options.reference.empty()) {
        cv::Mat reference = cv::imread(options.reference, cv::IMREAD_GRAYSCALE);
        ImageDiff diff = compare_images(&reference, &sobel);
        std::cout << "correctness max_pixel_difference=" << diff.max_abs_diff
                  << " differing_pixels=" << diff.differing_pixels
                  << " pass=" << (diff.identical ? "yes" : "no") << "\n";
        return diff.identical ? 0 : 1;
    }
    return 0;
}
