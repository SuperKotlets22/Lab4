// Компиляция: g++ -std=c++20 -pthread -O2 task1.cpp -o task1
#include <iostream>
#include <vector>
#include <thread>
#include <atomic>
#include <mutex>
#include <chrono>
#include <semaphore> // Требует C++20
#include <condition_variable>
#include <random>
#include <iomanip>
#include <sstream>
#include <algorithm>

using namespace std;
using namespace std::chrono_literals;

// ==================== Базовый класс ====================
class SyncPrimitive {
public:
    virtual void lock() = 0;
    virtual void unlock() = 0;
    virtual string name() const = 0;
    virtual ~SyncPrimitive() = default;
};

// ==================== 1. Mutex ====================
// Стандартный мьютекс ОС
class MutexPrimitive : public SyncPrimitive {
    mutex mtx;
public:
    void lock() override { mtx.lock(); }
    void unlock() override { mtx.unlock(); }
    string name() const override { return "Mutex"; }
};

// ==================== 2. Semaphore ====================
// Обертка над системным семафором (C++20)
class SemaphorePrimitive : public SyncPrimitive {
    std::binary_semaphore sem{1};
public:
    void lock() override { sem.acquire(); }
    void unlock() override { sem.release(); }
    string name() const override { return "Semaphore"; }
};

// ==================== 3. SemaphoreSlim ====================
// Пользовательская реализация "легкого" семафора на атомиках
class SemaphoreSlimPrimitive : public SyncPrimitive {
    atomic<int> count;
public:
    explicit SemaphoreSlimPrimitive(int initial = 1) : count(initial) {}
    
    void lock() override {
        while (true) {
            int expected = count.load(memory_order_acquire);
            // Пытаемся уменьшить счетчик, если он > 0
            if (expected > 0 && count.compare_exchange_strong(expected, expected - 1, memory_order_acquire)) {
                return;
            }
            // Если не вышло - уступаем процессор (не уходим в глубокий сон ядра)
            this_thread::yield();
        }
    }
    
    void unlock() override { 
        count.fetch_add(1, memory_order_release); 
    }
    string name() const override { return "SemaphoreSlim"; }
};

// ==================== 4. SpinLock ====================
// Активное ожидание (Busy Wait). Жжет CPU, но очень быстр для коротких секций.
class SpinLockPrimitive : public SyncPrimitive {
    atomic_flag flag = ATOMIC_FLAG_INIT;
public:
    void lock() override {
        while (flag.test_and_set(memory_order_acquire)) {
            // Крутимся в цикле без yield (самый агрессивный вариант)
        }
    }
    void unlock() override { 
        flag.clear(memory_order_release); 
    }
    string name() const override { return "SpinLock"; }
};

// ==================== 5. SpinWait ====================
// "Умный" SpinLock: сначала крутится, потом уступает поток.
class SpinWaitPrimitive : public SyncPrimitive {
    atomic_flag flag = ATOMIC_FLAG_INIT;
public:
    void lock() override {
        int attempts = 0;
        while (flag.test_and_set(memory_order_acquire)) {
            if (++attempts > 100) {
                this_thread::yield(); // Уступаем квант времени
                attempts = 0;
            }
        }
    }
    void unlock() override { 
        flag.clear(memory_order_release); 
    }
    string name() const override { return "SpinWait"; }
};

// ==================== 6. Monitor ====================
// Реализация паттерна Монитор через Mutex + Condition Variable.
// Эмулирует тяжеловесную синхронизацию.
class MonitorPrimitive : public SyncPrimitive {
    mutex mtx;
    condition_variable cv;
    bool locked = false;
public:
    void lock() override {
        unique_lock<mutex> lock(mtx);
        // Ждем, пока освободится
        cv.wait(lock, [this]() { return !locked; });
        locked = true;
    }
    void unlock() override {
        unique_lock<mutex> lock(mtx);
        locked = false;
        cv.notify_one();
    }
    string name() const override { return "Monitor"; }
};

// ==================== 7. Barrier ====================
// Барьер синхронизации.
// ВАЖНО: Барьер не предназначен для взаимного исключения (mutex), 
// он предназначен для ожидания N потоков. 
// В контексте бенчмарка lock() работает как arrive_and_wait().
class BarrierPrimitive : public SyncPrimitive {
    mutex mtx;
    condition_variable cv;
    int waiting_threads = 0;
    int total_threads;
    int generation = 0; // Чтобы различать фазы барьера
public:
    explicit BarrierPrimitive(int threads) : total_threads(threads) {}

    void lock() override {
        unique_lock<mutex> lock(mtx);
        int gen = generation;
        
        if (++waiting_threads == total_threads) {
            // Последний пришел - всех будим
            waiting_threads = 0;
            generation++;
            cv.notify_all();
        } else {
            // Остальные ждут
            cv.wait(lock, [this, gen]() { return gen != generation; });
        }
    }

    void unlock() override { 
        // Барьер не требует явного unlock в классическом понимании мьютекса,
        // так как все выходят из lock() одновременно.
    }
    
    string name() const override { return "Barrier"; }
};


// ==================== Бенчмарк ====================

// Функция нагрузки (эмуляция работы в критической секции)
void heavy_work(int iterations) {
    volatile int x = 0;
    for (int i = 0; i < iterations; ++i) x += i;
}

long long run_benchmark(SyncPrimitive& prim, int num_threads, int iterations, int work_in_cs) {
    vector<thread> threads;
    atomic<long long> total_time{0};
    
    // Барьер требует пересоздания или сброса для честного теста, 
    // но наш BarrierPrimitive циклический, так что ок.
    
    auto worker = [&](int id) {
        auto start = chrono::high_resolution_clock::now();
        for (int i = 0; i < iterations; ++i) {
            prim.lock();
            heavy_work(work_in_cs);
            prim.unlock();
        }
        auto end = chrono::high_resolution_clock::now();
        total_time += chrono::duration_cast<chrono::microseconds>(end - start).count();
    };

    for (int i = 0; i < num_threads; ++i) threads.emplace_back(worker, i);
    for (auto& t : threads) t.join();

    return total_time / num_threads; // Среднее время на поток
}

// Тест на масштабируемость (разное кол-во потоков)
void scalability_test() {
    cout << "\n==============================================" << endl;
    cout << "       SCALABILITY & PRIMITIVE COMPARISON      " << endl;
    cout << "==============================================" << endl;

    // Параметры теста
    vector<int> thread_counts = {1, 2, 4, 8}; // Кол-во потоков
    int work_iters = 100;                     // Сложность работы внутри КС (маленькая, чтобы проверить overhead)
    int benchmark_iters = 100000;               // Сколько раз захватывать лок

    // Инициализация примитивов
    // Barrier требует знания кол-ва потоков при создании, поэтому создадим его внутри цикла
    MutexPrimitive mtx;
    SemaphorePrimitive sem;
    SemaphoreSlimPrimitive semSlim;
    SpinLockPrimitive spin;
    SpinWaitPrimitive spinWait;
    MonitorPrimitive monitor;

    // Заголовок таблицы
    cout << setw(8) << "Threads" 
         << setw(12) << "Mutex" 
         << setw(12) << "Sem" 
         << setw(12) << "SemSlim" 
         << setw(12) << "SpinLock" 
         << setw(12) << "SpinWait" 
         << setw(12) << "Monitor" 
         << setw(12) << "Barrier" << endl;
    cout << string(92, '-') << endl;

    for (int t : thread_counts) {
        BarrierPrimitive barrier(t);

        long long t_mtx = run_benchmark(mtx, t, benchmark_iters, work_iters);
        long long t_sem = run_benchmark(sem, t, benchmark_iters, work_iters);
        long long t_slim = run_benchmark(semSlim, t, benchmark_iters, work_iters);
        long long t_spin = run_benchmark(spin, t, benchmark_iters, work_iters);
        long long t_wait = run_benchmark(spinWait, t, benchmark_iters, work_iters);
        long long t_mon = run_benchmark(monitor, t, benchmark_iters, work_iters);
        long long t_bar = run_benchmark(barrier, t, benchmark_iters, work_iters);

        cout << setw(8) << t 
             << setw(12) << t_mtx 
             << setw(12) << t_sem 
             << setw(12) << t_slim 
             << setw(12) << t_spin 
             << setw(12) << t_wait 
             << setw(12) << t_mon 
             << setw(12) << t_bar << endl;
    }
}

int main() {
    // Демонстрация
    cout << "Starting Synchronization Primitives Benchmark..." << endl;
    cout << "Results are average execution time in microseconds (us)." << endl;
    
    scalability_test();

    return 0;
}