// Synthetic boundary and partition correctness tests for the persistent pool and Lab 7 halo kernel.
// Compares, pixel for pixel, against an independent textbook reference (generic 3x3 coefficient
// loops, zero outer border, the project's gray_value() and gradient_magnitude() arithmetic) and the
// scalar sobel_at() path. Covers degenerate sizes (rows/cols < 3), more threads than rows, uneven
// partitions, saturating content, and pool reuse across frames with different content.
// Build/run from thread_pool/:  make test
#include <opencv2/opencv.hpp>
#include <cstdio>
#include <random>
#include <vector>
#include "memory_pipelines.hpp"

static cv::Mat reference(const cv::Mat& bgr) {
    cv::Mat gray(bgr.rows, bgr.cols, CV_8UC1), out(bgr.rows, bgr.cols, CV_8UC1, cv::Scalar(0));
    for (int r = 0; r < bgr.rows; r++)
        for (int c = 0; c < bgr.cols; c++) { cv::Vec3b p = bgr.at<cv::Vec3b>(r, c); gray.at<uint8_t>(r, c) = gray_value(p[0], p[1], p[2]); }
    static const int KX[3][3] = {{-1, 0, 1}, {-2, 0, 2}, {-1, 0, 1}}, KY[3][3] = {{1, 2, 1}, {0, 0, 0}, {-1, -2, -1}};
    for (int r = 1; r + 1 < bgr.rows; r++)
        for (int c = 1; c + 1 < bgr.cols; c++) {
            int gx = 0, gy = 0;
            for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) {
                int v = gray.at<uint8_t>(r + i, c + j); gx += KX[i + 1][j + 1] * v; gy += KY[i + 1][j + 1] * v; }
            out.at<uint8_t>(r, c) = gradient_magnitude(gx, gy);
        }
    return out;
}

static cv::Mat make(int rows, int cols, int pattern, std::mt19937& rng) {
    cv::Mat m(rows, cols, CV_8UC3);
    for (int r = 0; r < rows; r++) for (int c = 0; c < cols; c++) {
        cv::Vec3b v;
        switch (pattern) {
            case 0: v = cv::Vec3b(rng() & 255, rng() & 255, rng() & 255); break;            // random
            case 1: v = cv::Vec3b(0, 0, 0); break;                                         // all black
            case 2: v = cv::Vec3b(255, 255, 255); break;                                   // all white
            case 3: v = ((r + c) & 1) ? cv::Vec3b(255, 255, 255) : cv::Vec3b(0, 0, 0); break; // checkerboard: saturates magnitude
            case 4: v = (c >= cols / 2) ? cv::Vec3b(255, 255, 255) : cv::Vec3b(0, 0, 0); break; // vertical edge
            default: v = (r >= rows / 2) ? cv::Vec3b(255, 255, 255) : cv::Vec3b(0, 0, 0); break; // horizontal edge (crosses partitions)
        }
        m.at<cv::Vec3b>(r, c) = v;
    }
    return m;
}

int main() {
    const int sizes[][2] = {{1, 1}, {1, 7}, {7, 1}, {2, 2}, {2, 9}, {3, 3}, {3, 4}, {4, 3}, {5, 7}, {7, 5},
                            {8, 8}, {9, 16}, {17, 33}, {31, 3}, {3, 31}, {64, 37}, {101, 97}, {216, 384}};
    const int threads[] = {1, 2, 3, 4, 5, 7, 8, 16};
    std::mt19937 rng(4420);
    long cases = 0, failures = 0;
    for (auto& s : sizes) for (int pat = 0; pat < 6; pat++) {
        cv::Mat a = make(s[0], s[1], pat, rng), b = make(s[0], s[1], 0, rng);
        cv::Mat ref_a = reference(a), ref_b = reference(b);
        cv::Mat ga(s[0], s[1], CV_8UC1), scalar(s[0], s[1], CV_8UC1);
        cv::Mat a_copy = a.clone(); grayscale_at(&a_copy, &ga); sobel_at(&ga, &scalar);
        cases++; if (cv::countNonZero(scalar != ref_a)) { failures++; std::printf("FAIL scalar %dx%d pat%d\n", s[0], s[1], pat); }
        for (int t : threads) {
            SobelWorkerPool pool(s[0], s[1], t);
            cv::Mat out(s[0], s[1], CV_8UC1, cv::Scalar(77));
            // pool: frame A, then a different frame B (reuse), then A again
            const cv::Mat* frames[] = {&a, &b, &a}; const cv::Mat* refs[] = {&ref_a, &ref_b, &ref_a};
            for (int k = 0; k < 3; k++) {
                cv::Mat in = frames[k]->clone(); out.setTo(77);
                bool ok = pool.valid() && pool.process(&in, &out);
                cases++; if (!ok || cv::countNonZero(out != *refs[k])) { failures++; std::printf("FAIL pool %dx%d pat%d t%d frame%d (ok=%d)\n", s[0], s[1], pat, t, k, ok); }
            }
            // Lab 7 halo kernel with caller-owned buffers sized like the Lab 7 driver
            const int w = std::min(t, s[0]); std::vector<cv::Mat> halos;
            for (int i = 0; i < w; i++) { int ob = s[0] * i / w, oe = s[0] * (i + 1) / w;
                halos.emplace_back(std::min(s[0], oe + 1) - std::max(0, ob - 1), s[1], CV_8UC1); }
            cv::Mat in = a.clone(); out.setTo(77);
            int rc = sobel_threaded_halo_preallocated(&in, &out, t, &halos);
            cases++; if (!rc || cv::countNonZero(out != ref_a)) { failures++; std::printf("FAIL lab7 %dx%d pat%d t%d (rc=%d)\n", s[0], s[1], pat, t, rc); }
        }
    }
    std::printf("synthetic tests: %ld cases, %ld failures -> %s\n", cases, failures, failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
