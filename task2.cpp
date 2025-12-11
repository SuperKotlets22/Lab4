// g++ -std=c++17 -pthread -O2 task2.cpp -o task2
#include <iostream>
#include <vector>
#include <string>
#include <random>
#include <algorithm>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <iomanip>

using namespace std;

struct SessionResult {
    int semester;
    string subject;
    int grade; // 2..5
};

struct Student {
    string fio;
    string group;
    vector<SessionResult> results;
};

// Генерация данных
vector<Student> generate_data(int count) {
    vector<Student> students;
    students.reserve(count);
    
    mt19937 gen(12345);
    uniform_int_distribution<int> grade_dist(2, 5);
    uniform_int_distribution<int> group_num_dist(1, 5);
    
    // Предметы на русском
    vector<string> subjects = {"Математика", "Программирование", "Физика", "История"};
    
    for(int i=0; i<count; ++i) {
        Student s;
        s.fio = "Студент_" + to_string(i);
        s.group = "АВТФ-" + to_string(group_num_dist(gen));
        
        for(int sem=1; sem<=2; ++sem) {
            for(const auto& subj : subjects) {
                s.results.push_back({sem, subj, grade_dist(gen)});
            }
        }
        students.push_back(s);
    }
    return students;
}

// Проверка на стипендию (все оценки >= 4)
bool has_scholarship(const Student& s, int target_semester) {
    bool found_semester = false;
    for(const auto& res : s.results) {
        if (res.semester == target_semester) {
            found_semester = true;
            if (res.grade < 4) return false;
        }
    }
    return found_semester;
}

// Однопоточная обработка
pair<vector<string>, int> process_single(const vector<Student>& students, const string& target_group, int target_sem) {
    vector<string> result_names;
    int count = 0;
    
    auto dummy_work = []() { volatile int x=0; for(int i=0; i<1000; ++i) x++; };

    for(const auto& s : students) {
        dummy_work(); 
        if(s.group == target_group && has_scholarship(s, target_sem)) {
            result_names.push_back(s.fio);
            count++;
        }
    }
    return {result_names, count};
}

// Многопоточная обработка
pair<vector<string>, int> process_multi(const vector<Student>& students, const string& target_group, int target_sem, int num_threads) {
    vector<string> final_names;
    atomic<int> final_count{0};
    vector<thread> threads;
    mutex res_mutex;

    size_t chunk_size = students.size() / num_threads;

    auto worker = [&](size_t start, size_t end) {
        vector<string> local_names;
        int local_count = 0;
        
        auto dummy_work = []() { volatile int x=0; for(int i=0; i<1000; ++i) x++; };

        for(size_t i = start; i < end; ++i) {
            dummy_work();
            const auto& s = students[i];
            if(s.group == target_group && has_scholarship(s, target_sem)) {
                local_names.push_back(s.fio);
                local_count++;
            }
        }

        lock_guard<mutex> lock(res_mutex);
        final_names.insert(final_names.end(), local_names.begin(), local_names.end());
        final_count += local_count;
    };

    for(int i=0; i<num_threads; ++i) {
        size_t start = i * chunk_size;
        size_t end = (i == num_threads - 1) ? students.size() : start + chunk_size;
        threads.emplace_back(worker, start, end);
    }

    for(auto& t : threads) t.join();

    return {final_names, final_count.load()};
}

int main() {
    const int DATA_SIZE = 100000;
    const string TARGET_GROUP = "АВТФ-1";
    const int TARGET_SEM = 1;

    cout << "Генерация " << DATA_SIZE << " студентов..." << endl;
    auto data = generate_data(DATA_SIZE);

    cout << "--- Однопоточный режим ---" << endl;
    auto start = chrono::high_resolution_clock::now();
    auto res_single = process_single(data, TARGET_GROUP, TARGET_SEM);
    auto end = chrono::high_resolution_clock::now();
    auto time_single = chrono::duration_cast<chrono::milliseconds>(end - start).count();
    cout << "Время: " << time_single << " мс. Найдено студентов: " << res_single.second << endl;

    cout << "--- Многопоточный режим (4 потока) ---" << endl;
    start = chrono::high_resolution_clock::now();
    auto res_multi = process_multi(data, TARGET_GROUP, TARGET_SEM, 4);
    end = chrono::high_resolution_clock::now();
    auto time_multi = chrono::duration_cast<chrono::milliseconds>(end - start).count();
    cout << "Время: " << time_multi << " мс. Найдено студентов: " << res_multi.second << endl;

    cout << "Ускорение: " << (double)time_single / time_multi << "x" << endl;

    if (res_single.second == res_multi.second) cout << "Результаты совпадают!" << endl;
    else cout << "Ошибка: Результаты не совпадают!" << endl;

    return 0;
}