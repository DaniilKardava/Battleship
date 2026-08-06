#include "GameStateManager.h"
#include "WeightMethods.h"
#include "main_helpers.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <vector>

using namespace std;

namespace
{
constexpr int grid_size = 4;
constexpr int ship_length = 2;
constexpr int ship_count = 3;
constexpr int samples_per_beta = 4000;
constexpr int burn_in_sweeps = 50;
constexpr int seed = 20260802;
constexpr double beta_min = 0.0;
constexpr double beta_max = 6.0;
constexpr double beta_step = 0.25;

int configuration_energy(const vector<Ship> &positions, int a, int b, int c)
{
    vector<int> grid(grid_size * grid_size, 0);
    for (int id : {a, b, c})
    {
        const Ship &ship = positions[id];
        for (int i = 0; i < ship.len; ++i)
        {
            ++grid[ship.rows[i] * grid_size + ship.cols[i]];
        }
    }

    int energy = 0;
    for (int occupants : grid)
    {
        energy += max(0, occupants - 1);
    }
    return energy;
}
}

int main()
{
    vector<Ship> positions;
    compute_total_positions(grid_size, ship_length, positions);

    const int max_total_energy = ship_count * ship_length;
    vector<long long> density(max_total_energy + 1, 0);
    for (int a = 0; a < static_cast<int>(positions.size()); ++a)
        for (int b = 0; b < static_cast<int>(positions.size()); ++b)
            for (int c = 0; c < static_cast<int>(positions.size()); ++c)
                ++density[configuration_energy(positions, a, b, c)];

    vector<double> betas;
    vector<double> exact_means;
    vector<double> sampled_means;
    vector<double> standard_errors;

    OverflowBoltzmann weighting(0.0f);
    GameStateManager manager(grid_size, ship_length, ship_count, positions, &weighting, seed);

    const int beta_count = static_cast<int>(round((beta_max - beta_min) / beta_step)) + 1;
    for (int beta_index = 0; beta_index < beta_count; ++beta_index)
    {
        const double beta = beta_min + beta_index * beta_step;
        weighting.beta = static_cast<float>(beta);

        double partition = 0.0;
        double weighted_energy = 0.0;
        for (int energy = 0; energy <= max_total_energy; ++energy)
        {
            const double mass = density[energy] * exp(-beta * energy);
            partition += mass;
            weighted_energy += energy * mass;
        }
        const double exact_mean = weighted_energy / partition;

        vector<double> observations;
        observations.reserve(samples_per_beta);
        for (int sample = 0; sample < samples_per_beta; ++sample)
        {
            manager.reset();
            for (int sweep = 0; sweep < burn_in_sweeps; ++sweep)
            {
                for (const Ship *ship : manager.active_ships)
                {
                    manager.remove_ship(*ship);
                    manager.place_ship(positions[manager.sample_shipid()]);
                }
                manager.update_active_ships();
            }
            observations.push_back(manager.grid_energy);
        }

        const double sampled_mean = accumulate(observations.begin(), observations.end(), 0.0) / observations.size();
        double squared_deviation = 0.0;
        for (double observation : observations)
            squared_deviation += pow(observation - sampled_mean, 2);
        const double sample_variance = squared_deviation / (observations.size() - 1);
        const double standard_error = sqrt(sample_variance / observations.size());

        betas.push_back(beta);
        exact_means.push_back(exact_mean);
        sampled_means.push_back(sampled_mean);
        standard_errors.push_back(standard_error);
        cout << fixed << setprecision(2) << "beta=" << beta
             << " exact=" << setprecision(6) << exact_mean
             << " sampled=" << sampled_mean << '\n';
    }

    double exact_integral = 0.0;
    double sampled_integral = 0.0;
    double squared_error = 0.0;
    double max_absolute_error = 0.0;
    for (size_t i = 0; i < betas.size(); ++i)
    {
        const double error = sampled_means[i] - exact_means[i];
        squared_error += error * error;
        max_absolute_error = max(max_absolute_error, abs(error));
        if (i > 0)
        {
            exact_integral += beta_step * (exact_means[i - 1] + exact_means[i]) / 2.0;
            sampled_integral += beta_step * (sampled_means[i - 1] + sampled_means[i]) / 2.0;
        }
    }

    const long long total_configurations = static_cast<long long>(pow(positions.size(), ship_count));
    const long long exact_zero_energy = density[0];
    const double exact_log_ratio = log(static_cast<double>(total_configurations) / exact_zero_energy);
    const double sampled_zero_energy_estimate = total_configurations * exp(-sampled_integral);
    const double rmse = sqrt(squared_error / betas.size());

    filesystem::create_directories("experiments/results");
    ofstream csv("experiments/results/small_exact_validation.csv");
    csv << "beta,exact_mean_energy,sampled_mean_energy,standard_error\n";
    csv << fixed << setprecision(8);
    for (size_t i = 0; i < betas.size(); ++i)
        csv << betas[i] << ',' << exact_means[i] << ',' << sampled_means[i] << ',' << standard_errors[i] << '\n';

    ofstream json("experiments/results/small_exact_validation.json");
    json << fixed << setprecision(8)
         << "{\n"
         << "  \"experiment\": \"small_exact_validation\",\n"
         << "  \"model\": \"ordered labeled ships with replacement; overflow energy\",\n"
         << "  \"grid_size\": " << grid_size << ",\n"
         << "  \"ship_length\": " << ship_length << ",\n"
         << "  \"ship_count\": " << ship_count << ",\n"
         << "  \"single_ship_positions\": " << positions.size() << ",\n"
         << "  \"total_configurations\": " << total_configurations << ",\n"
         << "  \"exact_zero_energy_configurations\": " << exact_zero_energy << ",\n"
         << "  \"samples_per_beta\": " << samples_per_beta << ",\n"
         << "  \"burn_in_sweeps\": " << burn_in_sweeps << ",\n"
         << "  \"seed\": " << seed << ",\n"
         << "  \"beta_min\": " << beta_min << ",\n"
         << "  \"beta_max\": " << beta_max << ",\n"
         << "  \"beta_step\": " << beta_step << ",\n"
         << "  \"curve_rmse\": " << rmse << ",\n"
         << "  \"max_absolute_error\": " << max_absolute_error << ",\n"
         << "  \"exact_log_partition_ratio\": " << exact_log_ratio << ",\n"
         << "  \"trapezoid_exact_integral_0_to_6\": " << exact_integral << ",\n"
         << "  \"trapezoid_sampled_integral_0_to_6\": " << sampled_integral << ",\n"
         << "  \"sampled_zero_energy_estimate\": " << sampled_zero_energy_estimate << "\n"
         << "}\n";

    cout << "\nRMSE: " << rmse
         << "\nExact zero-energy configurations: " << exact_zero_energy
         << "\nEstimated zero-energy configurations: " << sampled_zero_energy_estimate << '\n';
}
