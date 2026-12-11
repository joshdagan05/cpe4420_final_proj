/************************
 * File: memory_pipelines.hpp
 *
 * Description: This file is the header for the Lab 4 grayscale + Sobel pipelines. All three
 *          pipelines use the Lab 3 baseline arithmetic and differ only in how memory is
 *          accessed:
 *              - full-frame, cv::Mat::at() per pixel      (Part 1 baseline / Part 3)
 *              - full-frame, row pointers from ptr()      (Part 3)
 *              - three-row streaming buffer               (Part 5)
 *
 *          Every buffer is allocated by the caller before the timed region; these functions
 *          never allocate.
 *
 * Author: Diego Romero
 *
 *
 ***************************/

#ifndef MEMORY_PIPELINES_HPP
#define MEMORY_PIPELINES_HPP

#include <opencv2/opencv.hpp>
#include <stdint.h>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

// shared arithmetic
uint8_t gray_value(uint8_t blue, uint8_t green, uint8_t red);
uint8_t gradient_magnitude(int x_acc, int y_acc);

// full-frame pipeline, cv::Mat::at() access
int grayscale_at(cv::Mat* rgb_frame, cv::Mat* gray_frame);
int sobel_at(cv::Mat* gray_frame, cv::Mat* sobel_frame);

// full-frame pipeline, row-pointer access
void grayscale_row_ptr(const uint8_t* rgb_row, uint8_t* gray_row, int cols);
void sobel_row_ptr(const uint8_t* above, const uint8_t* current, const uint8_t* below,
                   uint8_t* sobel_row, int cols);
void zero_row_ptr(uint8_t* row, int cols);
int grayscale_ptr(cv::Mat* rgb_frame, cv::Mat* gray_frame);
int sobel_ptr(cv::Mat* gray_frame, cv::Mat* sobel_frame);

// Multithreaded fused grayscale + Sobel pipeline.  Each worker owns a contiguous
// range of Sobel output rows and computes one extra grayscale row above and below
// that range (when present), so workers need no synchronization while processing.
// thread_count is selected at runtime; the function returns 0 for invalid input.
int sobel_threaded_halo(cv::Mat* rgb_frame, cv::Mat* sobel_frame, int thread_count);

// Same threaded-halo kernel with caller-owned per-worker grayscale buffers. This is used by
// the Lab 7 benchmark so worker-buffer allocation stays outside the repeated measured loop.
int sobel_threaded_halo_preallocated(cv::Mat* rgb_frame, cv::Mat* sobel_frame, int thread_count,
                                     std::vector<cv::Mat>* halo_buffers);

// Persistent version of the threaded-halo pipeline.  The worker threads and their private
// halo buffers are created once and reused for every frame, eliminating per-frame thread
// construction and joining.  A caller must keep the pool's frame geometry unchanged.
class SobelWorkerPool {
public:
    /** Creates a pool whose frame dimensions remain fixed for its lifetime. */
    SobelWorkerPool(int rows, int cols, int thread_count);
    /** Stops and joins all worker threads. */
    ~SobelWorkerPool();

    SobelWorkerPool(const SobelWorkerPool&) = delete;
    SobelWorkerPool& operator=(const SobelWorkerPool&) = delete;

    /** Reports whether construction created all requested worker resources. */
    bool valid() const;
    /** Returns the number of active worker threads. */
    int worker_count() const;
    /** Processes one BGR frame and waits until all output bands are complete. */
    bool process(cv::Mat* rgb_frame, cv::Mat* sobel_frame);

private:
    /** Entry point for one fixed-band worker thread. */
    void worker_main(int worker_index);

    int rows_ = 0;
    int cols_ = 0;
    int workers_ = 0;
    std::vector<cv::Mat> halo_buffers_;
    std::vector<std::thread> threads_;
    std::mutex mutex_;
    std::condition_variable job_ready_;
    std::condition_variable job_complete_;
    cv::Mat* rgb_frame_ = nullptr;
    cv::Mat* sobel_frame_ = nullptr;
    unsigned long generation_ = 0;
    int completed_workers_ = 0;
    bool stopping_ = false;
};

// three-row streaming pipeline
int sobel_streaming(cv::Mat* rgb_frame, cv::Mat* row_buffers, cv::Mat* sobel_frame);

#endif
