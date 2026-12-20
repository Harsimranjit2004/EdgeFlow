// W4-A06 — real-adapter compatibility integration test (ADR-0008 D11).
//
// Takes the tensor contract from the real ExecuTorch adapter (W3 method
// metadata), extracts requirements (A03), resolves against the real capability
// report (A02) and checks both the positive case and the fail-closed operator
// case. Does not execute the model — W3 parity remains the correctness gate.
#include "adapter/executorch/executorch_adapter.h"
#include "adapter/executorch/executorch_capabilities.h"
#include "compat/requirements.h"
#include "compat/resolver.h"

#include <iostream>
#include <stdexcept>
#include <string>

int main(int argc, char** argv) {
    const std::string model_path = argc > 1 ? argv[1] : "models/tinycnn.pte";

    try {
        using namespace edgeflow::compat;

        edgeflow::adapter::executorch::ExecuTorchAdapter adapter(model_path);

        ModelDescriptor descriptor;
        descriptor.verified_identity = model_path;
        descriptor.format = "pte";
        descriptor.input_spec = adapter.input_spec();
        descriptor.output_spec = adapter.output_spec();

        const RequirementExtraction extraction = extract_model_requirements(descriptor);
        if (!extraction.ok) {
            throw std::runtime_error("requirement extraction failed: " + extraction.error);
        }
        if (!edgeflow::tensor_specs_match(adapter.input_spec(), extraction.requirements.input_spec) ||
            !edgeflow::tensor_specs_match(adapter.output_spec(),
                                          extraction.requirements.output_spec)) {
            throw std::runtime_error("extracted requirements do not match W3 method metadata");
        }
        if (extraction.requirements.operators_known.state != EvidenceState::Unknown) {
            throw std::runtime_error("operators_known must stay Unknown without an inventory");
        }

        DeviceProfile device;
        device.device_id = "host-macos-arm64";
        device.source = "compatibility integration test profile";

        const RuntimeCapabilities capabilities =
            edgeflow::adapter::executorch::executorch_runtime_capabilities();

        const ResolutionResult resolved =
            resolve_candidates(extraction.requirements, {capabilities}, device);
        if (!resolved.ok) {
            throw std::runtime_error("resolution failed: " + resolved.error);
        }
        if (resolved.eligible.size() != 1 || !resolved.rejected.empty()) {
            throw std::runtime_error("real model metadata did not resolve to the executorch "
                                     "candidate:\n" + describe(resolved));
        }
        if (resolved.eligible[0].runtime_id != "executorch") {
            throw std::runtime_error("wrong runtime selected");
        }

        // Requiring an operator the report does not cover must fail closed:
        // Unknown, excluded, with a reason naming the operator.
        ModelDescriptor with_operator = descriptor;
        with_operator.operator_inventory_declared = true;
        with_operator.required_operators = {"aten::convolution"};
        const RequirementExtraction operator_extraction =
            extract_model_requirements(with_operator);
        if (!operator_extraction.ok) {
            throw std::runtime_error("operator extraction failed: " + operator_extraction.error);
        }
        const ResolutionResult unknown =
            resolve_candidates(operator_extraction.requirements, {capabilities}, device);
        if (!unknown.ok || !unknown.eligible.empty() || unknown.rejected.size() != 1) {
            throw std::runtime_error("operator requirement must not resolve:\n" + describe(unknown));
        }
        if (unknown.rejected[0].result.outcome != CompatibilityOutcome::Unknown) {
            throw std::runtime_error("operator requirement outcome must be Unknown");
        }
        bool found_reason = false;
        for (const Reason& reason : unknown.rejected[0].result.reasons) {
            if (reason.requirement == "operator:aten::convolution" &&
                reason.observed.state == EvidenceState::Unknown) {
                found_reason = true;
            }
        }
        if (!found_reason) {
            throw std::runtime_error("missing Unknown operator reason:\n" + describe(unknown));
        }

        std::cout << "ExecuTorch compatibility integration passed: real model metadata resolves "
                     "to executorch (report "
                  << capabilities.report_version << ")\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
