#include "timeSeriesSource.h"
#include "imgui.h"
#include "imgui/misc/cpp/imgui_stdlib.h"

unique_ptr<TimeSeriesSource> ArrayEnvSourceSpec::create() {
    return make_unique<ArrayEnvSource>(this);
}

ArrayEnvSource::ArrayEnvSource(ArrayEnvSourceSpec* spec) : parent(spec) {
    envelopeData.resize(16);
    stepIsKeyFrame.resize(16);
    for(int i = 0; i < 16; i++) {
        envelopeData[i] = 16 - i;
        stepIsKeyFrame[i] = false;
    }
    envelopeData[15] = 0;
    stepIsKeyFrame[0] = true;
    stepIsKeyFrame[15] = true;
}

int ArrayEnvSource::evaluate(int initial, int t) {
    if(envelopeData.size() == 0) return 0;
    t += initial;
    if(t >= envelopeData.size()) return envelopeData.back();
    if(t < 0) return envelopeData.front();
    return envelopeData[t];
}

void ArrayEnvSource::interpolate() {
    int lastKeyFrameIdx = -1;
    for(int i = 0; i < envelopeData.size(); ++i) {
        if(stepIsKeyFrame[i]) {
            if(lastKeyFrameIdx != -1) {
                int frameDelta = i - lastKeyFrameIdx;
                int valueDelta = envelopeData[i] - envelopeData[lastKeyFrameIdx];
                if(frameDelta > 1) {
                    for(int inter = 1; inter < frameDelta; ++inter) {
                        envelopeData[lastKeyFrameIdx + inter] = envelopeData[lastKeyFrameIdx] + ((valueDelta * inter) / frameDelta);
                    } 
                }
            }
            lastKeyFrameIdx = i;
        }
    }
}

bool ArrayEnvSource::draw_instrument_ui() {
    bool wasModified = false;
    ImGui::TextUnformatted(parent->name.c_str());
    if(ImGui::Button("-")) {
        wasModified = true;
		if(envelopeData.size() > 1) {
				envelopeData.pop_back();
                bool wasKeyFrame = stepIsKeyFrame.back();
                stepIsKeyFrame.pop_back();
                stepIsKeyFrame.back() = wasKeyFrame;
		}
    }
    ImGui::SameLine();
    for(int i = 0; i < envelopeData.size(); ++i) {
        ImGui::PushID(i);
        if(i > 0) ImGui::SameLine();
        bool stepWasKeyFrame = stepIsKeyFrame[i];
        if(stepWasKeyFrame) {
            ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(0.9f, 0.9f, 0.0f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(1.0f, 1.0f, 0.0f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.3f, 0.3f, 0.0f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.5f, 0.5f, 0.0f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.4f, 0.4f, 0.0f, 1.0f));
        }
        if(ImGui::VSliderScalar("##envSlider",ImVec2(8,64), ImGuiDataType_U8, &(envelopeData[i]), &parent->min, &parent->max, nullptr, ImGuiSliderFlags_AlwaysClamp)) {
            stepIsKeyFrame[i] = true;
            wasModified = true;
        } else if(ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            stepIsKeyFrame[i] = false;
            wasModified = true;
        }
        if(stepWasKeyFrame) {
            ImGui::PopStyleColor();
            ImGui::PopStyleColor();
            ImGui::PopStyleColor();
            ImGui::PopStyleColor();
            ImGui::PopStyleColor();
        }
        ImGui::PopID();
    }
    ImGui::SameLine();
    if(ImGui::Button("+")) {
		int lastVal = envelopeData.back();
		envelopeData.emplace_back();
		envelopeData.back() = lastVal;
        stepIsKeyFrame.emplace_back();
        stepIsKeyFrame.back() = false;
        wasModified = true;
    }
    if(wasModified) {
        interpolate();
    }

    return wasModified;
}

void ArrayEnvSourceSpec::draw_setup_ui() {
    ImGui::TextUnformatted("Name:");
    ImGui::SameLine();
    ImGui::InputText("##Name", &name);
    ImGui::TextUnformatted("Range");
    ImGui::SameLine();
    ImGui::InputInt("##Min", &min);
    ImGui::SameLine();
    ImGui::InputInt("##Max", &max);
}

TimeSeriesSourceType ArrayEnvSource::type() {
    return TimeSeriesSourceType::ARRAY;
}

void ArrayEnvSourceSpec::print(std::ostream& os) const {
    os << "ARRAY \"" << name << "\" " << min << " " << max << std::endl; 
}

void ArrayEnvSourceSpec::scan(std::istream& is) {
    getQuotedString(is, name) >> min >> max;
}

void ArrayEnvSource::print(std::ostream& os) const {
    os << "-1 " << parent->min << " " << parent->max << " " << envelopeData.size();
    for(int i = 0; i < envelopeData.size(); ++i) {
        if(stepIsKeyFrame[i]) {
            os << " k";
        }
        os << " " << envelopeData[i];
    }
    os << std::endl;
}

void ArrayEnvSource::writeBinary(std::ostream& os) const {
    os.put((char)envelopeData.size());
    for(int i = 0; i < envelopeData.size(); ++i) {
        os.put((char)((-128 * (envelopeData[i] - parent->min) / (parent->max - parent->min)) + 128));
    }
}

std::unique_ptr<TimeSeriesSource> ArrayEnvSource::clone() const {
    return std::make_unique<ArrayEnvSource>(*this);
}

void ArrayEnvSource::scan(std::istream& is) {
    int arraySize;
    char letter;
    int min = 0;
    int max = 16;
    float scaling = 1.0f;
    is >> arraySize;
    if(arraySize == -1) {
        is >> min;
        is >> max;
        is >> arraySize;
    }

    if((min != parent->min) || (max != parent->max)) {
        scaling = ((float)(parent->max - parent->min)) / ((float)(max - min));
    }

    envelopeData.resize(arraySize);
    stepIsKeyFrame.resize(arraySize);
    for(int i = 0; i < arraySize; ++i) {
        if(is >> envelopeData[i]) {
            stepIsKeyFrame[i] = false;
        } else {
            is.clear();
            is >> letter;
            if(letter == 'k') {
                stepIsKeyFrame[i] = true;
            }
            is >> envelopeData[i];
        }
        envelopeData[i] -= min;
        envelopeData[i] *= scaling;
        envelopeData[i] += parent->min;
    }

    interpolate();
}

ostream& operator<<(ostream& os, const TimeSeriesSourceSpec& tsss) {
    tsss.print(os);
    return os;
}

unique_ptr<TimeSeriesSourceSpec> deserializeTimeSeriesSourceSpec(std::istream& is) {
    std::string typeName;
    is >> typeName;
    unique_ptr<TimeSeriesSourceSpec> newSourceSpec = nullptr;
    if(typeName == "ARRAY") {
        newSourceSpec = make_unique<ArrayEnvSourceSpec>();
    }
    if(newSourceSpec != nullptr) {
        newSourceSpec->scan(is);
    }
    return newSourceSpec;
}

ostream& operator<<(ostream& os, const TimeSeriesSource& tss) {
    tss.print(os);
    return os;
}

