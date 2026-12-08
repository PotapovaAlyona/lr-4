#include <iostream>
#include <vector>
#include <thread>
#include <chrono>
#include <random>
#include <iomanip>
#include <limits>
#include <algorithm>
#include <string>

using namespace std;

// Класс замера времени (как в Задании 1)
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

// Структура, описывающая кость домино
struct Domino {
    int side1;
    int side2;
};

// Вспомогательная структура для хранения набора найденных костей
struct DominoSet {
    bool has[7][7] = {{false}};

    void add(int a, int b) {
        if (a >= 0 && a <= 6 && b >= 0 && b <= 6) {
            if (a > b) swap(a, b);
            has[a][b] = true;
        }
    }

    void merge(const DominoSet& other) {
        for (int i = 0; i <= 6; ++i) {
            for (int j = i; j <= 6; ++j) {
                if (other.has[i][j]) {
                    has[i][j] = true;
                }
            }
        }
    }

    vector<Domino> getMissing() const {
        vector<Domino> missing;
        for (int i = 0; i <= 6; ++i) {
            for (int j = i; j <= 6; ++j) {
                if (!has[i][j]) {
                    missing.push_back({i, j});
                }
            }
        }
        return missing;
    }

    bool equals(const DominoSet& other) const {
        for (int i = 0; i <= 6; ++i) {
            for (int j = i; j <= 6; ++j) {
                if (has[i][j] != other.has[i][j]) return false;
            }
        }
        return true;
    }
};

// Однопоточная обработка массива костей домино
DominoSet processSingleThread(const vector<Domino>& data) {
    DominoSet result;
    for (size_t i = 0; i < data.size(); ++i) {
        result.add(data[i].side1, data[i].side2);
    }
    return result;
}

// Многопоточная обработка массива костей домино
DominoSet processMultiThread(const vector<Domino>& data, int numThreads) {
    vector<thread> threads;
    vector<DominoSet> localSets(numThreads);

    size_t chunkSize = data.size() / numThreads;

    for (int t = 0; t < numThreads; ++t) {
        size_t start = t * chunkSize;
        size_t end = (t == numThreads - 1) ? data.size() : start + chunkSize;

        threads.emplace_back([&data, &localSets, t, start, end]() {
            for (size_t i = start; i < end; ++i) {
                localSets[t].add(data[i].side1, data[i].side2);
            }
        });
    }

    for (auto& th : threads) {
        th.join();
    }

    DominoSet totalResult;
    for (int t = 0; t < numThreads; ++t) {
        totalResult.merge(localSets[t]);
    }
    return totalResult;
}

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
            cout << "Ошибка! Число должно быть от " << minVal << " до " << maxVal << ".\n";
        } else {
            break;
        }
    }
    return val;
}

int main() {
    int numThreads = inputInt("Введите количество потоков (1-16): ", 1, 16);
    int dataSize = inputInt("Введите размер массива данных (10 - 20000000): ", 10, 20000000);

    cout << "\n--- НАСТРОЙКА ТЕСТОВЫХ ДАННЫХ ---\n";
    cout << "Укажите одну кость домино, которую нужно исключить при генерации,\n";
    cout << "чтобы проверить поиск недостающих костей (значения от 0 до 6):\n";
    int exA = inputInt("  Первое значение (0-6): ", 0, 6);
    int exB = inputInt("  Второе значение (0-6): ", 0, 6);
    if (exA > exB) swap(exA, exB);

    // Генерация массива структур Domino
    vector<Domino> data(dataSize);
    mt19937 rng(42);
    uniform_int_distribution<int> dist(0, 6);

    for (int i = 0; i < dataSize; ++i) {
        int a = dist(rng);
        int b = dist(rng);
        int minV = min(a, b);
        int maxV = max(a, b);

        // Исключаем выбранную пользователем кость (заменяем на [0|0])
        if (minV == exA && maxV == exB) {
            a = 0;
            b = 0;
        }
        data[i] = {a, b};
    }

    cout << "\n=== ПАРАМЕТРЫ ЗАПУСКА ===\n";
    cout << "Размер массива данных: " << dataSize << "\n";
    cout << "Количество потоков: " << numThreads << "\n";
    cout << "Исключённая кость: [" << exA << "|" << exB << "]\n\n";

    cout << "Примеры сгенерированных костей (первые 8):\n";
    cout << string(45, '-') << "\n";
    for (int i = 0; i < min(8, dataSize); ++i) {
        cout << "Элемент [" << i << "]: [" << data[i].side1 << "|" << data[i].side2 << "]\n";
    }
    cout << string(45, '-') << "\n\n";

    StopWatch timer;

    // 1. Однопоточная обработка
    cout << "ОДНОПОТОЧНАЯ ОБРАБОТКА\n";
    timer.Start();
    DominoSet singleRes = processSingleThread(data);
    int singleTime = timer.Stop();
    cout << "Завершено.\n";
    cout << "Время: " << singleTime << " мкс\n\n";

    // 2. Многопоточная обработка
    cout << "МНОГОПОТОЧНАЯ ОБРАБОТКА (" << numThreads << " потоков)\n";
    timer.Start();
    DominoSet multiRes = processMultiThread(data, numThreads);
    int multiTime = timer.Stop();
    cout << "Завершено.\n";
    cout << "Время: " << multiTime << " мкс\n\n";

    // 3. Сравнение результатов и скорости
    double speedup = (multiTime > 0) ? static_cast<double>(singleTime) / multiTime : 1.0;
    double efficiency = (speedup / numThreads) * 100.0;

    cout << "РЕЗУЛЬТАТЫ ОБРАБОТКИ\n";
    cout << "Время однопоточной обработки: " << singleTime << " мкс\n";
    cout << "Время многопоточной обработки: " << multiTime << " мкс\n";
    cout << "Ускорение: " << fixed << setprecision(2) << speedup << "x\n";
    cout << "Эффективность: " << fixed << setprecision(2) << efficiency << "%\n\n";

    cout << "ПРОВЕРКА КОРРЕКТНОСТИ\n";
    if (singleRes.equals(multiRes)) {
        cout << "Результаты однопоточной и многопоточной обработки совпадают.\n\n";
    } else {
        cout << "ОШИБКА: Результаты не совпадают!\n\n";
    }

    // 4. Вывод недостающих костей домино
    vector<Domino> missing = multiRes.getMissing();
    cout << "ИТОГ ПОИСКА (ВАРИАНТ 7):\n";
    if (missing.empty()) {
        cout << "Недостающих костей нет — набор домино полный (все 28 костей).\n";
    } else {
        cout << "Не хватает костей для полного набора (" << missing.size() << " шт.):\n  ";
        for (size_t i = 0; i < missing.size(); ++i) {
            cout << "[" << missing[i].side1 << "|" << missing[i].side2 << "]";
            if (i + 1 < missing.size()) cout << ", ";
        }
        cout << "\n";
    }

    return 0;
}
