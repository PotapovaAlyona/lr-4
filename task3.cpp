#include <iostream>
#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <iomanip>
#include <limits>
#include <string>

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
        return static_cast<int>(chrono::duration_cast<chrono::milliseconds>(end_time - start_time).count());
    }
};

class BankersAlgorithm {
private:
    int numProcesses;
    int numResources;

    vector<int> available;
    vector<vector<int>> maxDemand;
    vector<vector<int>> allocation;
    vector<vector<int>> need;

    mutex mtx;
    condition_variable cv;

    int approvedRequests = 0;
    int rejectedRequests = 0;

    void printVector(const vector<int>& vec) const {
        cout << "[ ";
        for (size_t i = 0; i < vec.size(); ++i) {
            cout << vec[i] << (i + 1 < vec.size() ? " " : "");
        }
        cout << " ]";
    }

    bool isSafeState(vector<int>& safeSequence) {
        vector<int> work = available;
        vector<bool> finish(numProcesses, false);
        safeSequence.clear();

        while (static_cast<int>(safeSequence.size()) < numProcesses) {
            bool found = false;
            for (int p = 0; p < numProcesses; ++p) {
                if (!finish[p]) {
                    bool canFinish = true;
                    for (int r = 0; r < numResources; ++r) {
                        if (need[p][r] > work[r]) {
                            canFinish = false;
                            break;
                        }
                    }

                    if (canFinish) {
                        for (int r = 0; r < numResources; ++r) {
                            work[r] += allocation[p][r];
                        }
                        finish[p] = true;
                        safeSequence.push_back(p);
                        found = true;
                    }
                }
            }
            if (!found) {
                return false;
            }
        }
        return true;
    }

public:
    BankersAlgorithm(int p, int r, const vector<int>& avail, const vector<vector<int>>& maxD)
        : numProcesses(p), numResources(r), available(avail), maxDemand(maxD) {
        allocation.assign(p, vector<int>(r, 0));
        need = maxDemand;
    }

    void printInitialState() const {
        cout << "\nИнициализация системы:\n";
        cout << "Количество потоков (процессов): " << numProcesses << "\n";
        cout << "Типов ресурсов: " << numResources << "\n";
        cout << "Доступные ресурсы Available: ";
        printVector(available);
        cout << "\n\nМатрица максимальных потребностей (Max):\n";
        for (int p = 0; p < numProcesses; ++p) {
            cout << "  Поток P" << p << ": ";
            printVector(maxDemand[p]);
            cout << "\n";
        }
        cout << string(65, '-') << "\n";
    }

    void requestResources(int pid, const vector<int>& req) {
        unique_lock<mutex> lock(mtx);

        while (true) {
            bool enoughResources = true;
            for (int r = 0; r < numResources; ++r) {
                if (req[r] > available[r]) {
                    enoughResources = false;
                    break;
                }
            }

            if (enoughResources) {
                for (int r = 0; r < numResources; ++r) {
                    available[r] -= req[r];
                    allocation[pid][r] += req[r];
                    need[pid][r] -= req[r];
                }

                vector<int> safeSeq;
                if (isSafeState(safeSeq)) {
                    approvedRequests++;
                    cout << "[ОДОБРЕНО] Поток P" << pid << " получил ";
                    printVector(req);
                    cout << " | Остаток: ";
                    printVector(available);
                    cout << " | Путь: <";
                    for (size_t i = 0; i < safeSeq.size(); ++i) {
                        cout << "P" << safeSeq[i] << (i + 1 < safeSeq.size() ? "->" : "");
                    }
                    cout << ">\n";
                    return;
                } else {
                    for (int r = 0; r < numResources; ++r) {
                        available[r] += req[r];
                        allocation[pid][r] -= req[r];
                        need[pid][r] += req[r];
                    }
                    rejectedRequests++;
                    cout << "[ОТЛОЖЕНО] Запрос P" << pid << " ";
                    printVector(req);
                    cout << " отклонен (риск deadlock) -> ожидание...\n";
                }
            } else {
                rejectedRequests++;
                cout << "[ОЖИДАНИЕ] Поток P" << pid << " запросил ";
                printVector(req);
                cout << ", доступно ";
                printVector(available);
                cout << "\n";
            }

            cv.wait(lock);
        }
    }

    void releaseResources(int pid) {
        lock_guard<mutex> lock(mtx);
        for (int r = 0; r < numResources; ++r) {
            available[r] += allocation[pid][r];
            allocation[pid][r] = 0;
            need[pid][r] = maxDemand[pid][r];
        }
        cout << "[ЗАВЕРШЕН] Поток P" << pid << " вернул ресурсы. Доступно Available: ";
        printVector(available);
        cout << "\n";
        cv.notify_all();
    }

    vector<int> getNeed(int pid) {
        lock_guard<mutex> lock(mtx);
        return need[pid];
    }

    void printStatistics(int elapsedMs) const {
        cout << string(65, '-') << "\n";
        cout << "                 Статистика выполнения\n";
        cout << "Одобренных запросов на ресурсы: " << approvedRequests << "\n";
        cout << "Отложенных запросов (ожиданий): " << rejectedRequests << "\n";
        cout << "Итоговый вектор Available: ";
        printVector(available);
        cout << "\nОбщее время выполнения: " << elapsedMs << " мс\n";
    }
};

int inputInt(const string& prompt, int minVal, int maxVal) {
    int val;
    while (true) {
        cout << prompt;
        cin >> val;
        if (cin.fail()) {
            cin.clear();
            cin.ignore(numeric_limits<streamsize>::max(), '\n');
            cout << "Ошибка! Введите целое число.\n";
        } else if (val < minVal || val > maxVal) {
            cout << "Ошибка! Значение должно быть от " << minVal << " до " << maxVal << ".\n";
        } else {
            break;
        }
    }
    return val;
}

int main() {
    cout << "------------------- АЛГОРИТМ БАНКИРА -------------------\n";
    cout << "(предотвращение взаимоблокировок / deadlock avoidance)\n\n";
    cout << "Выберите режим запуска:\n";
    cout << "  1 - Стандартные тестовые данные (5 потоков, 3 ресурса)\n";
    cout << "  2 - Ввести параметры вручную с клавиатуры\n";

    int mode = inputInt("Ваш выбор (1 или 2): ", 1, 2);

    int P = 5;
    int R = 3;
    vector<int> available;
    vector<vector<int>> maxDemand;

    if (mode == 1) {
        available = {6, 5, 4};
        maxDemand = {
            {5, 4, 3},
            {3, 2, 2},
            {6, 3, 2},
            {2, 2, 2},
            {4, 3, 3}
        };
    } else {
        P = inputInt("Введите количество потоков (2-10): ", 2, 10);
        R = inputInt("Введите количество типов ресурсов (1-5): ", 1, 5);

        available.resize(R);
        cout << "\nВведите доступное количество каждого ресурса (Available):\n";
        for (int r = 0; r < R; ++r) {
            available[r] = inputInt("  Ресурс R" + to_string(r) + " (1-50): ", 1, 50);
        }

        maxDemand.assign(P, vector<int>(R));
        cout << "\nВведите максимальные потребности каждого потока (не больше Available):\n";
        for (int p = 0; p < P; ++p) {
            cout << "Поток P" << p << ":\n";
            for (int r = 0; r < R; ++r) {
                maxDemand[p][r] = inputInt("  Макс. потребность в R" + to_string(r) + " (0-" + to_string(available[r]) + "): ", 0, available[r]);
            }
        }
    }

    BankersAlgorithm banker(P, R, available, maxDemand);
    banker.printInitialState();

    StopWatch timer;
    timer.Start();

    vector<thread> workers;
    for (int i = 0; i < P; ++i) {
        workers.emplace_back([&banker, i, R]() {
            vector<int> totalNeed = banker.getNeed(i);
            vector<int> firstReq(R), secondReq(R);

            for (int r = 0; r < R; ++r) {
                firstReq[r] = totalNeed[r] / 2;
                secondReq[r] = totalNeed[r] - firstReq[r];
            }

            this_thread::sleep_for(chrono::milliseconds(80 * (i + 1)));

            banker.requestResources(i, firstReq);
            this_thread::sleep_for(chrono::milliseconds(150));

            banker.requestResources(i, secondReq);
            this_thread::sleep_for(chrono::milliseconds(200));

            banker.releaseResources(i);
        });
    }

    for (auto& w : workers) {
        w.join();
    }

    int totalMs = timer.Stop();
    banker.printStatistics(totalMs);

    cout << "\nВсе потоки успешно завершились без взаимоблокировок.\n";
    return 0;
}
