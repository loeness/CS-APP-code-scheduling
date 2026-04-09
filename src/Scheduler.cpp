#include "Scheduler.h"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <limits>
#include <queue>

ScheduleResult Scheduler::schedule(const std::vector<Instruction>& instructions,
                                   std::vector<DAGNode>& nodes,
                                   TieBreakingPolicy policy) {
    ScheduleResult result;
    int n = static_cast<int>(nodes.size());
    computePriorities(instructions, nodes);
    int cycle = 0;

    std::vector<int> ready = getReadyNodes(nodes);

    // Pair: <node_index, finish_cycle>
    std::vector<std::pair<int, int>> inflight;

    while (result.order.size() < static_cast<size_t>(n)) {

        if (!ready.empty()) {

            int bestIdx = selectBestNode(ready, nodes, instructions, policy);

            ready.erase(std::remove(ready.begin(), ready.end(), bestIdx), ready.end());
            result.order.push_back(bestIdx);
            nodes[bestIdx].scheduled = true;
            nodes[bestIdx].schedule_cycle = static_cast<int>(result.order.size()) - 1;

            inflight.push_back({bestIdx, cycle + instructions[bestIdx].latency});

            for (const auto& edge : nodes[bestIdx].successors) {
                if (edge.type == DependencyType::WAR || edge.type == DependencyType::WAW) {
                    nodes[edge.target_node].unscheduled_predecessors--;
                    if (nodes[edge.target_node].unscheduled_predecessors == 0) {
                        ready.push_back(edge.target_node);
                    }
                }
            }
        }

        cycle++;

        for (auto it = inflight.begin(); it != inflight.end(); ) {
            if (it->second <= cycle) {
                int finishedIdx = it->first;

                for (const auto& edge : nodes[finishedIdx].successors) {
                    if (edge.type == DependencyType::RAW) {
                        nodes[edge.target_node].unscheduled_predecessors--;
                        if (nodes[edge.target_node].unscheduled_predecessors == 0) {
                            ready.push_back(edge.target_node);
                        }
                    }
                }
                it = inflight.erase(it); 
            } else {
                ++it;
            }
        }
    }
    result.total_cycles = cycle;
    return result;
}

ScheduleResult Scheduler::scheduleFast(const std::vector<Instruction>& instructions,
                                       std::vector<DAGNode>& nodes,
                                       TieBreakingPolicy policy,
                                       bool verbose) {
    ScheduleResult result;
    // TODO: BONUS: Optimize code as fast as you can
    (void)verbose;
    int n = static_cast<int>(nodes.size());
    computePriorities(instructions, nodes);
    int cycle = 0;

    auto readyCmp = [&](int a, int b) {
        if (nodes[a].priority != nodes[b].priority) return nodes[a].priority < nodes[b].priority;
        if (policy == TieBreakingPolicy::MOST_CHILD) {
            if (nodes[a].successors.size() != nodes[b].successors.size())
                return nodes[a].successors.size() < nodes[b].successors.size();
        } else if (policy == TieBreakingPolicy::LPT) {
            if (instructions[a].latency != instructions[b].latency)
                return instructions[a].latency < instructions[b].latency;
        }
        return nodes[a].inst_index > nodes[b].inst_index;
    };
    std::priority_queue<int, std::vector<int>, decltype(readyCmp)> readyQueue(readyCmp);

    struct InflightInst {
        int idx;
        int finishCycle;

        bool operator>(const InflightInst& other) const { return finishCycle > other.finishCycle; }
    };
    std::priority_queue<InflightInst, std::vector<InflightInst>, std::greater<InflightInst>> inflightQueue;

    for (int i = 0; i < n; ++i) {
        if (nodes[i].unscheduled_predecessors == 0) readyQueue.push(i);
    }

    while (result.order.size() < static_cast<size_t>(n)) {

        if (!readyQueue.empty()) {
            int bestIdx = readyQueue.top();
            readyQueue.pop();

            result.order.push_back(bestIdx);
            nodes[bestIdx].scheduled = true;
            nodes[bestIdx].schedule_cycle = static_cast<int>(result.order.size()) - 1;

            inflightQueue.push({bestIdx, cycle + instructions[bestIdx].latency});

            for (const auto& edge : nodes[bestIdx].successors) {
                if (edge.type != DependencyType::RAW) {
                    nodes[edge.target_node].unscheduled_predecessors--;
                    if (nodes[edge.target_node].unscheduled_predecessors == 0) readyQueue.push(edge.target_node);
                }
            }
        }

        cycle++;

        while (!inflightQueue.empty() && inflightQueue.top().finishCycle <= cycle) {
            int finishedIdx = inflightQueue.top().idx;
            inflightQueue.pop();

            for (const auto& edge : nodes[finishedIdx].successors) {
                if (edge.type == DependencyType::RAW) {
                    nodes[edge.target_node].unscheduled_predecessors--;
                    if (nodes[edge.target_node].unscheduled_predecessors == 0) readyQueue.push(edge.target_node);
                }
            }
        }
    }

    result.total_cycles = cycle;
    return result;
}

void Scheduler::computePriorities(const std::vector<Instruction>& instructions,
                                  std::vector<DAGNode>& nodes) {
    std::vector<bool> visited(nodes.size(), false);

    // Calculate priority for each node
    for (size_t i = 0; i < nodes.size(); i++) {
        if (!visited[i]) {
            computeCriticalPath(static_cast<int>(i), instructions, nodes, visited);
        }
    }
}

int Scheduler::computeCriticalPath(int nodeIdx,
                                   const std::vector<Instruction>& instructions,
                                   std::vector<DAGNode>& nodes,
                                   std::vector<bool>& visited) {
    // TODO: Implement this function
    if (visited[nodeIdx])
    {
        return nodes[nodeIdx].priority;
    }

    int myLatency = instructions[nodeIdx].latency;
    int maxChild_contribution = 0;
    for (const auto& edge : nodes[nodeIdx].successors)
    {
        int child_index = edge.target_node;

        int child_priority = computeCriticalPath(child_index,instructions,nodes,visited);

        int contribution = 0;
        if (edge.type == DependencyType::RAW) 
        {
            contribution = child_priority;
        }
        else
        {
            contribution = child_priority - instructions[child_index].latency;
        }

        if (contribution > maxChild_contribution)
        {
            maxChild_contribution = contribution;
        }
    }

    nodes[nodeIdx].priority = myLatency + maxChild_contribution;
    visited[nodeIdx] = true;

    return nodes[nodeIdx].priority;
}

std::vector<int> Scheduler::getReadyNodes(const std::vector<DAGNode>& nodes) {
    std::vector<int> ready;

    for (size_t i = 0; i < nodes.size(); i++) {
        // Node ready conditions:
        // 1. Not scheduled
        // 2. All predecessors scheduled (unscheduled_predecessors == 0)
        if (!nodes[i].scheduled && nodes[i].unscheduled_predecessors == 0) {
            ready.push_back(static_cast<int>(i));
        }
    }

    return ready;
}

int Scheduler::selectBestNode(const std::vector<int>& readyNodes,
                              const std::vector<DAGNode>& nodes,
                              const std::vector<Instruction>& instructions,
                              TieBreakingPolicy policy) {
    // Select node with highest priority
    // If priorities are equal, use tie-breaking policy
    // TODO: Implement Other Tie Condition
    int bestNode = readyNodes[0];
    int bestPriority = nodes[bestNode].priority;

    for (int nodeIdx : readyNodes) {
        int currentPriority = nodes[nodeIdx].priority;

        if (currentPriority > bestPriority) {
            bestPriority = currentPriority;
            bestNode = nodeIdx;
        } else if (currentPriority == bestPriority) {
            // Tie-breaking based on policy
            bool shouldReplace = false;

            switch (policy) {
                case TieBreakingPolicy::MOST_CHILD: {
                    size_t currSize = nodes[nodeIdx].successors.size();
                    size_t bestSize = nodes[bestNode].successors.size();
                    if (currSize != bestSize) {
                        shouldReplace = (currSize > bestSize);
                    } else {
                        shouldReplace = (nodeIdx < bestNode); 
                    }
                    break;
                }
                case TieBreakingPolicy::LPT: {
                    int currLat = instructions[nodeIdx].latency;
                    int bestLat = instructions[bestNode].latency;
                    if (currLat != bestLat) {
                        shouldReplace = (currLat > bestLat);
                    } else {
                        shouldReplace = (nodeIdx < bestNode); 
                    }
                    break;
                }
                case TieBreakingPolicy::SMALLER_INDEX:
                default:
                    shouldReplace = (nodeIdx < bestNode);
                    break;
            }

            if (shouldReplace) {
                bestNode = nodeIdx;
            }
        }
    }
    return bestNode;
}

void Scheduler::updateSuccessors(int nodeIdx, std::vector<DAGNode>& nodes) {
    for (const auto& edge : nodes[nodeIdx].successors) {
        int succIdx = edge.target_node;
        nodes[succIdx].unscheduled_predecessors--;
    }
}

void Scheduler::printSchedule(const ScheduleResult& result,
                              const std::vector<Instruction>& instructions,
                              const std::vector<DAGNode>& nodes,
                              std::ostream& os) {
    os << "\n";
    os << "Scheduling Result\n\n";

    // Print original order
    os << "Original instruction order:\n";
    os << "─────────────────────────────────────────────────────────────────\n";
    for (size_t i = 0; i < instructions.size(); i++) {
        os << "  " << std::setw(2) << i << ": " << instructions[i].raw_text << "\n";
    }

    os << "\n";

    // Print scheduled order
    os << "Scheduled instruction order:\n";
    os << "─────────────────────────────────────────────────────────────────\n";
    for (size_t i = 0; i < result.order.size(); i++) {
        int instIdx = result.order[i];
        os << "  " << std::setw(2) << i << ": [Orig " << std::setw(2) << instIdx << "] "
           << instructions[instIdx].raw_text << " (priority: " << nodes[instIdx].priority << ")\n";
    }

    os << "\n";
    os << "Scheduling statistics:\n";
    os << "─────────────────────────────────────────────────────────────────\n";
    os << "  Instruction count: " << instructions.size() << "\n";
    os << "\n";
}

// Simulation model:
// Assume infinite functional units (ignore resource conflicts)
// RAW dependency: successor must wait for predecessor start + edge latency (data ready)
// Edge latency = predecessor instruction execution latency, represents time to produce result
// WAR/WAW dependency: only need to guarantee order, successor can start after predecessor starts
// Instruction start time = max(issue position, all dependency ready times)
// Instruction completion time = start time + instruction latency
// Total cycles = completion time of last instruction
//
// This model shows how scheduling can hide latency by reordering instructions
SimulationResult Scheduler::simulateExecution(const std::vector<int>& order,
                                              const std::vector<Instruction>& instructions,
                                              const std::vector<DAGNode>& nodes) {
    SimulationResult result;
    int n = static_cast<int>(instructions.size());

    result.start_cycle.resize(n, 0);
    result.end_cycle.resize(n, 0);

    std::vector<int> order_position(n, -1);
    for (size_t i = 0; i < order.size(); i++) {
        order_position[order[i]] = static_cast<int>(i);
    }

    for (int pos = 0; pos < static_cast<int>(order.size()); pos++) {
        int inst_idx = order[pos];
        const Instruction& inst = instructions[inst_idx];
        const DAGNode& node = nodes[inst_idx];

        // Consider all predecessor completion times + edge latency
        int earliest_start = pos;  // At least wait for own issue slot

        for (const auto& pred_edge : node.predecessors) {
            int pred_idx = pred_edge.target_node;

            // Predecessor must have been scheduled (before current instruction)
            if (order_position[pred_idx] < pos) {
                int ready_time;
                if (pred_edge.type == DependencyType::RAW) {
                    ready_time = result.start_cycle[pred_idx] + instructions[pred_idx].latency;
                } else {
                    ready_time = result.start_cycle[pred_idx] + 1;
                }
                earliest_start = std::max(earliest_start, ready_time);
            }
        }

        result.start_cycle[inst_idx] = earliest_start;
        result.end_cycle[inst_idx] = earliest_start + inst.latency;
    }

    // Total cycles = completion time of last completed instruction
    result.total_cycles = 0;
    for (int i = 0; i < n; i++) {
        result.total_cycles = std::max(result.total_cycles, result.end_cycle[i]);
    }

    return result;
}

void Scheduler::printComparison(const std::vector<Instruction>& instructions,
                                const std::vector<DAGNode>& nodes,
                                const ScheduleResult& scheduled_result,
                                std::ostream& os) {
    std::vector<int> original_order;
    for (size_t i = 0; i < instructions.size(); i++) {
        original_order.push_back(static_cast<int>(i));
    }

    SimulationResult original_sim = simulateExecution(original_order, instructions, nodes);

    SimulationResult scheduled_sim = simulateExecution(scheduled_result.order, instructions, nodes);

    os << "\n";
    os << "Scheduling Effectiveness Comparison\n\n";

    os << "Original order execution timeline:\n";
    os << "─────────────────────────────────────────────────────────────────\n";
    printTimeline(original_order, instructions, original_sim, os);

    os << "\n";

    os << "Scheduled order execution timeline:\n";
    os << "─────────────────────────────────────────────────────────────────\n";
    printTimeline(scheduled_result.order, instructions, scheduled_sim, os);

    os << "\n";

    os << "Performance comparison:\n";
    os << "─────────────────────────────────────────────────────────────────\n";
    os << "  Original order total cycles: " << original_sim.total_cycles << " cycles\n";
    os << "  Scheduled order total cycles: " << scheduled_sim.total_cycles << " cycles\n";

    int saved = original_sim.total_cycles - scheduled_sim.total_cycles;
    if (saved > 0) {
        double improvement = (static_cast<double>(saved) / original_sim.total_cycles) * 100.0;
        os << "  ─────────────────────────────────────────────────────────────\n";
        os << "  Cycles saved: " << saved << " cycles\n";
        os << "  Performance improvement: " << std::fixed << std::setprecision(1) << improvement
           << "%\n";
        os << "  ─────────────────────────────────────────────────────────────\n";
    } else if (saved < 0) {
        os << "  ─────────────────────────────────────────────────────────────\n";
        os << "  Note: Scheduled order cycles increased by " << (-saved) << " cycles\n";
        os << "  This may be because the original order was already optimal\n";
    } else {
        os << "  ─────────────────────────────────────────────────────────────\n";
        os << "  Same cycle count before and after scheduling, original order was already near "
              "optimal\n";
    }

    os << "\n";
}

void Scheduler::printTimeline(const std::vector<int>& order,
                              const std::vector<Instruction>& instructions,
                              const SimulationResult& sim,
                              std::ostream& os) {
    // Find max cycles to determine timeline width
    int max_cycle = sim.total_cycles;
    int timeline_width = std::min(max_cycle + 1, 40);  // Limit width

    os << "  Instruction" << std::string(14, ' ') << "Timeline (each unit=1 cycle)\n";
    os << "  " << std::string(26, ' ');

    for (int c = 0; c < timeline_width; c++) {
        if (c % 5 == 0) {
            os << c % 10;
        } else {
            os << " ";
        }
    }
    os << "\n";
    os << "  " << std::string(26, ' ') << std::string(timeline_width, '-') << "\n";

    for (int inst_idx : order) {
        const Instruction& inst = instructions[inst_idx];
        int start = sim.start_cycle[inst_idx];
        int end = sim.end_cycle[inst_idx];

        std::string inst_text = inst.raw_text;
        if (inst_text.length() > 20) {
            inst_text = inst_text.substr(0, 17) + "...";
        }

        os << "  [" << std::setw(2) << inst_idx << "] " << std::left << std::setw(20) << inst_text
           << std::right;

        for (int c = 0; c < timeline_width; c++) {
            if (c >= start && c < end) {
                os << "█";
            } else if (c < start) {
                os << "·";
            } else {
                os << " ";
            }
        }

        os << " [" << start << "-" << end << "]\n";
    }

    os << "  " << std::string(26, ' ') << std::string(timeline_width, '-') << "\n";
    os << "  Total execution cycles: " << max_cycle << " cycles\n";
}
