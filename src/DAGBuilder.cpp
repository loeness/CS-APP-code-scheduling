#include "DAGBuilder.h"

#include <iomanip>
#include <iostream>
#include <unordered_map>
#include <set>

std::vector<DAGNode> DAGBuilder::build(const std::vector<Instruction>& instructions) {
    std::vector<DAGNode> nodes;
    nodes.reserve(instructions.size());

    for (size_t i = 0; i < instructions.size(); i++) {
        nodes.emplace_back(static_cast<int>(i));
    }

    // Bonus: Build RAW/WAR/WAW dependencies in a single pass.
    std::unordered_map<std::string, int> lastWriter;
    std::unordered_map<std::string, std::vector<int>> activeReaders;

    for (size_t i = 0; i < instructions.size(); i++) {
        const Instruction& inst = instructions[i];
        int currIdx = static_cast<int>(i);

        // Deduplicate source registers within this instruction to avoid duplicate edges.
        std::vector<std::string> uniqueSrcRegs;
        uniqueSrcRegs.reserve(inst.src_regs.size());
        for (const auto& srcReg : inst.src_regs) {
            bool seen = false;
            for (const auto& existingReg : uniqueSrcRegs) {
                if (existingReg == srcReg) {
                    seen = true;
                    break;
                }
            }
            if (!seen) {
                uniqueSrcRegs.push_back(srcReg);
            }
        }

        // RAW: current read depends on the latest writer.
        for (const auto& srcReg : uniqueSrcRegs) {
            if (srcReg == "x0" || srcReg.empty()) {
                continue;  
            }
            auto writerIt = lastWriter.find(srcReg);
            if (writerIt != lastWriter.end()) {
                addEdge(nodes, writerIt->second, currIdx, DependencyType::RAW, srcReg);
            }
        }

        if (inst.hasDestReg() && inst.dest_reg != "x0") {
            const std::string& destReg = inst.dest_reg;

            // WAR: a write must stay after all prior readers since last write.
            auto readersIt = activeReaders.find(destReg);
            if (readersIt != activeReaders.end()) {
                for (int readerIdx : readersIt->second) {
                    addEdge(nodes, readerIdx, currIdx, DependencyType::WAR, destReg);
                }
                readersIt->second.clear();
            }

            // WAW: preserve order between consecutive writers.
            auto prevWriterIt = lastWriter.find(destReg);
            if (prevWriterIt != lastWriter.end()) {
                addEdge(nodes, prevWriterIt->second, currIdx, DependencyType::WAW, destReg);
            }
            lastWriter[destReg] = currIdx;
        }

        // Track this instruction as reader for its source registers.
        for (const auto& srcReg : uniqueSrcRegs) {
            if (srcReg == "x0" || srcReg == "zero") continue;
            activeReaders[srcReg].push_back(currIdx);
        }
    }

    for (auto& node : nodes) {
        node.unscheduled_predecessors = static_cast<int>(node.predecessors.size());
    }

    return nodes;
}

// Optimization: Only need to track the last write to each register
void DAGBuilder::detectRAW(const std::vector<Instruction>& instructions,
                           std::vector<DAGNode>& nodes) {
    std::map<std::string, int> lastWriter;

    for (size_t i = 0; i < instructions.size(); i++) {
        const Instruction& inst = instructions[i];

        for (const auto& srcReg : inst.src_regs) {
            auto it = lastWriter.find(srcReg);
            if (it != lastWriter.end()) {
                // Found RAW dependency
                int writerIdx = it->second;
                addEdge(nodes, writerIdx, static_cast<int>(i), DependencyType::RAW, srcReg);
            }
        }

        // Update last writer
        if (inst.hasDestReg()) {
            lastWriter[inst.dest_reg] = static_cast<int>(i);
        }
    }
}

void DAGBuilder::detectWAR(const std::vector<Instruction>& instructions,
                           std::vector<DAGNode>& nodes) {
    // TODO: Implement this function
    // Hint:
    // You need Track all readers of each register (after the last write)
    // Iterate each instruction, If current instruction writes a register, check previous readers
    // Add WAR dependency to all previous readers
    // WAR latency is 0 because read happens at instruction start
    std::map<std::string,std::set<int>> Currentreaders;

    for(size_t i = 0; i < instructions.size();i++)
    {
        const Instruction& inst = instructions[i];
        if (!inst.dest_reg.empty() && inst.dest_reg != "x0")
        {
            auto it = Currentreaders.find(inst.dest_reg);
            if (it != Currentreaders.end())
            {
                for (const int& index : it->second)
                {
                int readerIndex = index;
                addEdge(nodes,readerIndex,static_cast<int>(i),DependencyType::WAR,inst.dest_reg);
                }
                Currentreaders.erase(inst.dest_reg);
            }

            for (const auto& srcReg : inst.src_regs)
            {
           Currentreaders[srcReg].insert(static_cast<int>(i));
            }
        }
    }
}

void DAGBuilder::detectWAW(const std::vector<Instruction>& instructions,
                           std::vector<DAGNode>& nodes) {
    // TODO: Implement this function
    // Hint:
    // Track the last instruction that wrote to each register
    // WAW latency is 1, only need to guarantee order
    std::map<std::string,int> lastwriter;

    for (size_t i = 0; i < instructions.size(); i++) {
        const Instruction& inst = instructions[i];

        auto it = lastwriter.find(inst.dest_reg);
        if (it != lastwriter.end())
        {
            int writerIndex = it->second;
            addEdge(nodes,writerIndex,static_cast<int>(i),DependencyType::WAW,inst.dest_reg);
        }
        // Update last writer
        if (inst.hasDestReg()) {
            lastwriter[inst.dest_reg] = static_cast<int>(i);
        }
    }
}

void DAGBuilder::addEdge(
    std::vector<DAGNode>& nodes, int from, int to, DependencyType type, const std::string& reg) {
    for (const auto& edge : nodes[from].successors) {
        if (edge.target_node == to && edge.type == type && edge.reg == reg) {
            return;  // Edge already exists
        }
    }

    // from -> to
    nodes[from].successors.emplace_back(to, type, reg);

    // to <- from
    nodes[to].predecessors.emplace_back(from, type, reg);
}

void DAGBuilder::printDAG(const std::vector<DAGNode>& nodes,
                          const std::vector<Instruction>& instructions,
                          std::ostream& os) {
    os << "\n";
    os << "Dependency Graph (DAG)\n";
    os << "  [ <- ] Predecessors (instructions that must be completed first):\n";
    os << "  [ -> ] Successors (instructions that depend on this instruction):\n";
    os << "\n";

    for (size_t i = 0; i < nodes.size(); i++) {
        const auto& node = nodes[i];
        os << "Instruction " << i << ": " << instructions[i].raw_text << "\n";

        if (!node.predecessors.empty()) {
            for (const auto& edge : node.predecessors) {
                os << "   <- [" << edge.target_node << "] " << dependencyTypeToString(edge.type)
                   << " on " << edge.reg << "\n";
            }
        }

        if (!node.successors.empty()) {
            for (const auto& edge : node.successors) {
                os << "    -> [" << edge.target_node << "] " << dependencyTypeToString(edge.type)
                   << " on " << edge.reg << "\n";
            }
        }

        if (node.predecessors.empty() && node.successors.empty()) {
            os << "  (no dependencies)\n";
        }

        os << "\n";
    }
}
