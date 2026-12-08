#include <iostream>
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <random>
#include <iomanip>
#include <algorithm>
#include <limits>
#include <string>
#include <condition_variable>
#include <cmath>

using namespace std;

class StopWatch {
private:
    chrono::time_point<chrono::high_resolution_clock> start_time;

public:
    void Start() {
        start_time = chrono::high_resolution_clock::now();
    }

    int Stop() {
        auto end_time = chrono::high_resolution_clock::now();
        return static_cast<int>(chrono::duration_cast<chrono::microseconds>(end_time - start_time).count());
    }
};

class SpinWait {
    int spinCount = 0;

public:
    void spinOnce() {
        if (spinCount < 10) {
            #if defined(__x86_64__) || defined(__i386__)
                __asm__ __volatile__("pause");
            #endif
        } else if (spinCount < 20) {
            this_thread::yield();
        } else {
            this_thread::sleep_for(chrono::microseconds(1));
        }
        spinCount = (spinCount + 1) % 40;
    }

    void reset() {
        spinCount = 0;
    }
};

class SpinLock {
private:
    atomic_flag flag = ATOMIC_FLAG_INIT;

public:
    void lock() {
        while (flag.test_and_set(memory_order_acquire)) {
        }
    }

    void unlock() {
        flag.clear(memory_order_release);
    }
};

class Monitor {
private:
    mutex mtx;
    condition_variable cv;
    bool canEnter = true;

public:
    void lock() {
        unique_lock<mutex> lock(mtx);
        cv.wait(lock, [this]{ return canEnter; });
        canEnter = false;
    }

    void unlock() {
        {
            lock_guard<mutex> lock(mtx);
            canEnter = true;
        }
        cv.notify_one();
    }
};

class SimpleSemaphore {
private:
    mutex mtx;
    condition_variable cv;
    int count;

public:
    SimpleSemaphore(int initial = 1) : count(initial) {}

    void acquire() {
        unique_lock<mutex> lock(mtx);
        cv.wait(lock, [this]{ return count > 0; });
        count--;
    }

    void release() {
        {
            lock_guard<mutex> lock(mtx);
            count++;
        }
        cv.notify_one();
    }
};

class SimpleBarrier {
private:
    mutex mtx;
    condition_variable cv;
    int totalThreads;
    int waitingThreads;
    int generation;

public:
    SimpleBarrier(int threads) : totalThreads(threads), waitingThreads(0), generation(0) {}

    void arrive_and_wait() {
        unique_lock<mutex> lock(mtx);
        int gen = generation;

        waitingThreads++;

        if (waitingThreads == totalThreads) {
            waitingThreads = 0;
            generation++;
            cv.notify_all();
        } else {
            cv.wait(lock, [this, gen] { return gen != generation; });
        }
    }
};

struct BenchmarkResult {
    string methodName;
    int totalTimeMicros;
    int minThreadTime;
    int maxThreadTime;
    int avgThreadTime;
    double operationsPerSecond;
    vector<char> generatedChars;
    int totalOperations;
};

class SyncBenchmark {
private:
    int numThreads;
    int iterations;
    int workIterations;

    mutex stdMutex;
    SpinLock spinLock;
    SimpleSemaphore semaphore;
    SimpleBarrier* barrierPtr;

    vector<char> lastChars;
    vector<int> threadTimes;

    char getRandomAsciiChar() {
        static thread_local random_device rd;
        static thread_local mt19937 gen(rd());
        uniform_int_distribution<> dis(33, 126);
        return static_cast<char>(dis(gen));
    }

    void doWork() {
        double result = 0.0;
        random_device rd;
        mt19937 gen(rd());
        uniform_real_distribution<double> dist(0.0, 1.0);

        for (int i = 0; i < workIterations; ++i) {
            double x = dist(gen);
            result += sin(x) * cos(x) * tan(x);

            for (int j = 0; j < 10; ++j) {
                result += sqrt(x + j) * log(x + 1.0);
            }
        }

        volatile double keep = result;
        (void)keep;
    }

public:
    enum class SyncMethod {
        MUTEX,
        SEMAPHORE,
        BARRIER,
        SPINLOCK,
        SPINWAIT,
        MONITOR
    };

    SyncBenchmark(int threads, int iter, int work = 300)
        : numThreads(threads), iterations(iter), workIterations(work),
          semaphore(1), barrierPtr(new SimpleBarrier(threads)) {
        lastChars.resize(threads);
        threadTimes.resize(threads);
    }

    ~SyncBenchmark() {
        delete barrierPtr;
    }

    BenchmarkResult runBenchmark(SyncMethod method, const string& name) {
        fill(lastChars.begin(), lastChars.end(), ' ');
        fill(threadTimes.begin(), threadTimes.end(), 0);

        vector<thread> threads;
        atomic<bool> startFlag{false};
        atomic<int> totalOperations{0};

        StopWatch globalTimer;
        globalTimer.Start();

        for (int i = 0; i < numThreads; ++i) {
            threads.emplace_back([this, i, method, &startFlag, &totalOperations]() {
                while (!startFlag.load(memory_order_acquire)) {
                    this_thread::yield();
                }

                StopWatch threadTimer;
                threadTimer.Start();

                threadWork(i, method, totalOperations);

                threadTimes[i] = threadTimer.Stop();
            });
        }

        this_thread::sleep_for(chrono::milliseconds(10));
        startFlag.store(true, memory_order_release);

        for (auto& t : threads) {
            t.join();
        }

        int totalTime = globalTimer.Stop();

        int minTime = *min_element(threadTimes.begin(), threadTimes.end());
        int maxTime = *max_element(threadTimes.begin(), threadTimes.end());
        int avgTime = 0;
        for (int t : threadTimes) avgTime += t;
        avgTime /= numThreads;

        int expectedOperations = iterations * numThreads;
        if (totalOperations.load() != expectedOperations) {
            cerr << "ВНИМАНИЕ: " << name << " - возможная гонка данных! "
                 << "Ожидалось: " << expectedOperations
                 << ", получено: " << totalOperations.load() << endl;
        }

        return {
            name,
            totalTime,
            minTime,
            maxTime,
            avgTime,
            static_cast<double>(iterations * numThreads) / (totalTime / 1000000.0),
            lastChars,
            totalOperations.load()
        };
    }

private:
    void threadWork(int threadId, SyncMethod method, atomic<int>& totalOps) {
        vector<char> localChars;

        for (int i = 0; i < iterations; ++i) {
            char c = getRandomAsciiChar();
            localChars.push_back(c);

            switch (method) {
                case SyncMethod::MUTEX:
                    {
                        lock_guard<mutex> lock(stdMutex);
                        doWork();
                    }
                    break;

                case SyncMethod::SEMAPHORE:
                    {
                        semaphore.acquire();
                        doWork();
                        semaphore.release();
                    }
                    break;

                case SyncMethod::BARRIER:
                    doWork();
                    barrierPtr->arrive_and_wait();
                    break;

                case SyncMethod::SPINLOCK:
                    {
                        spinLock.lock();
                        doWork();
                        spinLock.unlock();
                    }
                    break;

                case SyncMethod::SPINWAIT:
                    {
                        static atomic<int> spinSync{0};
                        SpinWait spinner;

                        while (true) {
                            int expected = 0;
                            if (spinSync.compare_exchange_weak(expected, 1,
                                                              memory_order_acquire,
                                                              memory_order_relaxed)) {
                                doWork();
                                spinSync.store(0, memory_order_release);
                                break;
                            }
                            spinner.spinOnce();
                        }
                    }
                    break;

                case SyncMethod::MONITOR:
                    {
                        static Monitor monitor;
                        monitor.lock();
                        doWork();
                        monitor.unlock();
                    }
                    break;
            }

            totalOps.fetch_add(1, memory_order_relaxed);
            this_thread::sleep_for(chrono::microseconds(1));
        }

        if (!localChars.empty()) {
            lastChars[threadId] = localChars.back();
        }
    }
};

int input_thread_count() {
    int threads;
    while (true) {
        cout << "Введите число потоков (1-16): ";
        cin >> threads;

        if (cin.fail()) {
            cin.clear();
            cin.ignore(numeric_limits<streamsize>::max(), '\n');
            cout << "Ошибка! Введите число.\n";
        } else if (threads < 1 || threads > 16) {
            cout << "Ошибка! Число должно быть от 1 до 16.\n";
        } else {
            break;
        }
    }
    return threads;
}

void printBenchmarkTable(const vector<BenchmarkResult>& results) {
    cout << "\nStopWatch\n\n";

    cout << left << setw(15) << "Метод"
         << setw(18) << "Общее время (мкс)"
         << setw(15) << "Min (мкс)"
         << setw(15) << "Max (мкс)"
         << setw(15) << "Avg (мкс)"
         << setw(18) << "Операций/сек"
         << "Последние символы\n";

    cout << string(110, '-') << "\n";

    for (const auto& res : results) {
        cout << left << setw(15) << res.methodName
             << setw(18) << res.totalTimeMicros
             << setw(15) << res.minThreadTime
             << setw(15) << res.maxThreadTime
             << setw(15) << res.avgThreadTime
             << setw(18) << fixed << setprecision(0) << res.operationsPerSecond
             << setprecision(2);

        cout << "[";
        for (size_t i = 0; i < res.generatedChars.size(); ++i) {
            cout << "'" << res.generatedChars[i] << "'";
            if (i < res.generatedChars.size() - 1) cout << " ";
        }
        cout << "]\n";
    }
}

void printComparativeAnalysis(const vector<BenchmarkResult>& results) {
    cout << "\nBenchmarkDotNet\n\n";

    cout << "ГОНКА ASCII СИМВОЛОВ - СРАВНИТЕЛЬНЫЙ АНАЛИЗ:\n";
    cout << "┌─────────────────┬─────────────────┬─────────────────┬─────────────────┬─────────────────┐\n";
    cout << "│   Примитив      │  Время (мкс)    │  Отн.скорость   │  Операций/сек   │  ASCII символы  │\n";
    cout << "├─────────────────┼─────────────────┼─────────────────┼─────────────────┼─────────────────┤\n";

    auto fastestIt = min_element(results.begin(), results.end(),
        [](const auto& a, const auto& b) { return a.totalTimeMicros < b.totalTimeMicros; });

    if (fastestIt != results.end()) {
        int fastestTime = fastestIt->totalTimeMicros;

        for (const auto& res : results) {
            double relativeSpeed = (double)fastestTime / res.totalTimeMicros;
            double normalizedSpeed = 1.0 / relativeSpeed;

            cout << "│ " << left << setw(15) << res.methodName
                 << "│ " << setw(15) << res.totalTimeMicros
                 << "│ " << setw(14) << fixed << setprecision(2) << normalizedSpeed << "x"
                 << "│ " << setw(15) << fixed << setprecision(0) << res.operationsPerSecond
                 << "│ ";

            string chars;
            for (size_t i = 0; i < min((size_t)5, res.generatedChars.size()); ++i) {
                chars += res.generatedChars[i];
            }
            if (res.generatedChars.size() > 5) chars += "...";
            cout << left << setw(15) << chars << " │\n";
        }
    }

    cout << "└─────────────────┴─────────────────┴─────────────────┴─────────────────┴─────────────────┘\n";
}

int main() {
    int num_threads = input_thread_count();

    const int ITERATIONS = 2000;
    const int WORK_ITERATIONS = 300;

    cout << "\nГОНКА ASCII СИМВОЛОВ:\n";
    cout << "Потоков: " << num_threads << "\n";
    cout << "Итераций на поток: " << ITERATIONS << " (генерация символов)\n";
    cout << "ASCII диапазон: символы 33-126\n";
    cout << "Работа в критической секции: " << WORK_ITERATIONS << " операций\n\n";

    SyncBenchmark benchmark(num_threads, ITERATIONS, WORK_ITERATIONS);
    vector<BenchmarkResult> results;

    vector<pair<SyncBenchmark::SyncMethod, string>> tests = {
        {SyncBenchmark::SyncMethod::MUTEX, "MUTEX"},
        {SyncBenchmark::SyncMethod::SPINLOCK, "SPINLOCK"},
        {SyncBenchmark::SyncMethod::SPINWAIT, "SPINWAIT"},
        {SyncBenchmark::SyncMethod::SEMAPHORE, "SEMAPHORE"},
        {SyncBenchmark::SyncMethod::MONITOR, "MONITOR"},
        {SyncBenchmark::SyncMethod::BARRIER, "BARRIER"}
    };

    int testNum = 1;
    for (const auto& test : tests) {
        cout << testNum << " " << test.second << "\n\n";

        BenchmarkResult result = benchmark.runBenchmark(test.first, test.second);
        results.push_back(result);

        cout << "Время выполнения: " << result.totalTimeMicros << " микросекунд\n";
        cout << "Время потоков: Min=" << result.minThreadTime
             << " мкс, Max=" << result.maxThreadTime
             << " мкс, Avg=" << result.avgThreadTime << " мкс\n";
        cout << "Производительность: " << fixed << setprecision(0)
             << result.operationsPerSecond << " операций/сек\n";
        cout << "Сгенерированные символы (последние): ";
        for (size_t i = 0; i < result.generatedChars.size(); ++i) {
            cout << "'" << result.generatedChars[i] << "'";
            if (i < result.generatedChars.size() - 1) cout << " ";
        }
        cout << "\nВсего операций: " << result.totalOperations << "/"
             << (num_threads * ITERATIONS) << "\n\n";

        testNum++;
    }

    printBenchmarkTable(results);
    printComparativeAnalysis(results);

    auto fastest = *min_element(results.begin(), results.end(),
        [](const auto& a, const auto& b) { return a.totalTimeMicros < b.totalTimeMicros; });

    auto slowest = *max_element(results.begin(), results.end(),
        [](const auto& a, const auto& b) { return a.totalTimeMicros < b.totalTimeMicros; });

    cout << "\n----------------------StopWatch измерения для " << num_threads << " потоков(а):\n";
    cout << "Самый быстрый: " << fastest.methodName
         << " (" << fastest.totalTimeMicros << " мкс, "
         << fixed << setprecision(0) << fastest.operationsPerSecond << " оп/сек)\n";
    cout << "Самый медленный: " << slowest.methodName
         << " (" << slowest.totalTimeMicros << " мкс, "
         << fixed << setprecision(0) << slowest.operationsPerSecond << " оп/сек)\n";
    cout << "Разница: " << fixed << setprecision(1)
         << (double)slowest.totalTimeMicros / fastest.totalTimeMicros << " раз\n\n";

    auto mutexIt = find_if(results.begin(), results.end(),
        [](const auto& r) { return r.methodName == "MUTEX"; });

    if (mutexIt != results.end()) {
        cout << "----------------------BenchmarkDotNet-анализ с Mutex:\n";
        for (const auto& res : results) {
            if (res.methodName != "MUTEX") {
                double improvement = 100.0 * (mutexIt->totalTimeMicros - res.totalTimeMicros)
                                   / mutexIt->totalTimeMicros;
                cout << res.methodName << ": ";
                if (improvement > 0) {
                    cout << "быстрее на " << fixed << setprecision(1) << improvement << "%\n";
                } else {
                    cout << "медленнее на " << fixed << setprecision(1) << -improvement << "%\n";
                }
            }
        }
        cout << "\n";
    }

    cout << "----------------------Гонка ASCII символов успешно завершена:\n";
    cout << "Каждый поток сгенерировал " << ITERATIONS << " символов\n";
    cout << "Всего выполнено операций: " << (num_threads * ITERATIONS) << "\n";

    return 0;
}
