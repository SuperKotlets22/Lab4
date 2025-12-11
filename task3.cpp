// g++ -std=c++17 -pthread task3.cpp -o task3
#include <iostream>
#include <thread>
#include <mutex>
#include <vector>
#include <chrono>
#include <string>
#include <random>

using namespace std;

const int NUM_PHILOSOPHERS = 5;
mutex forks[NUM_PHILOSOPHERS];
mutex print_mutex;

void print_status(int id, string status) {
    lock_guard<mutex> lock(print_mutex);
    cout << "Философ " << id << " " << status << endl;
}

void dine(int id) {
    // Решение: Иерархия ресурсов
    int left_fork = id;
    int right_fork = (id + 1) % NUM_PHILOSOPHERS;

    // Всегда берем вилку с меньшим номером первую
    int first = min(left_fork, right_fork);
    int second = max(left_fork, right_fork);

    for (int i = 0; i < 3; ++i) {
        // 1. Размышляет
        print_status(id, "размышляет...");
        this_thread::sleep_for(chrono::milliseconds(100 + rand() % 200));

        // 2. Голоден
        print_status(id, "голоден, пытается взять вилки " + to_string(first) + " и " + to_string(second));
        
        {
            lock_guard<mutex> lock1(forks[first]);
            this_thread::sleep_for(chrono::milliseconds(10)); 
            lock_guard<mutex> lock2(forks[second]);

            // 3. Ест
            print_status(id, "ЕСТ, используя вилки " + to_string(left_fork) + " и " + to_string(right_fork));
            this_thread::sleep_for(chrono::milliseconds(200 + rand() % 200));
        }
        
        print_status(id, "закончил есть, кладет вилки.");
    }
    print_status(id, "ГОТОВО.");
}

int main() {
    srand(time(nullptr));
    cout << "=== Задача об обедающих философах (Иерархия ресурсов) ===" << endl;
    
    vector<thread> philosophers;
    for (int i = 0; i < NUM_PHILOSOPHERS; ++i) {
        philosophers.emplace_back(dine, i);
    }

    for (auto& p : philosophers) {
        p.join();
    }

    cout << "Симуляция завершена успешно. Взаимных блокировок нет." << endl;
    return 0;
}