#include "instrument.h"
#include "imgui.h"
#include "imgui/misc/cpp/imgui_stdlib.h"
#include "hash.h"
#include "serializationUtil.h"


Instrument::Instrument(Instrument&& other) noexcept = default;
Instrument& Instrument::operator=(Instrument&& other) noexcept = default;
Instrument::~Instrument() = default;

Instrument TemplateInstrument::create() {
    Instrument instr;
    instr.name = name;
    for(auto& envelope : envelopes) {
        instr.envelopes.emplace_back(envelope->create());
    }
    for(auto& param : params) {
        NamedInstrumentParam nip;
        nip.parent = &param;
        nip.value = 0;
        instr.params.emplace_back(nip);
    }
    return instr;
}

Instrument::Instrument(const Instrument& other) : name(other.name), params(other.params), vacant(other.vacant) {
    envelopes.reserve(other.envelopes.size());
    for (const auto& env : other.envelopes) {
        envelopes.push_back(env->clone()); 
    }
}

Instrument& Instrument::operator=(const Instrument& other) {
    if (this != &other) {
        Instrument temp(other);
        std::swap(*this, temp);
    }
    return *this;
}

void TemplateInstrument::renderConfigUI() {
    int i = 0;
    for(auto& envelope : envelopes) {
        ImGui::PushID(i++);
        envelope->draw_setup_ui();    
        ImGui::PopID();
    }
    for(auto& param : params) {
        ImGui::PushID(i++);
        ImGui::InputText("Name", &param.name);
        ImGui::SameLine();
        ImGui::InputInt("Min", &param.min);
        ImGui::SameLine();
        ImGui::InputInt("Max", &param.max);
        ImGui::PopID();
    }
}

void Instrument::renderConfigUI() {
        int i = 0;
        modified |= ImGui::InputText("Name", &name);
        for(auto& envelope : envelopes) {
            ImGui::PushID(i++);
            modified |= envelope->draw_instrument_ui();    
            ImGui::PopID();
        }
        for(auto& param : params) {
            ImGui::PushID(i++);
            ImGui::TextUnformatted(param.parent->name.c_str());
            ImGui::SameLine();
            modified |= ImGui::InputInt("Value", &param.value, 1, 1);
            ImGui::PopID();
        }
}

ostream& operator<<(ostream& os, const TemplateInstrument& ti) {
    os << "name \"" << ti.name << "\"" << std::endl;
    for(auto& envelope : ti.envelopes) {
        os << "envelope " << (*envelope) << "\n";
    }
    for(auto& param : ti.params) {
        os << "param \"" << param.name << "\" " << param.min << " " << param.max << std::endl;
    }
    os << "endStruct" << std::endl;
    return os;
}

istream& operator>>(istream& is, TemplateInstrument& ti) {
    std::string propName;
    is >> propName;
    while(propName != "endStruct") {
        switch(constHash(propName.c_str())) {
            case constHash("name"):
            getQuotedString(is, ti.name);
            break;
            case constHash("envelope"):
            ti.envelopes.emplace_back(deserializeTimeSeriesSourceSpec(is));
            break;
            case constHash("param"):
            ti.params.emplace_back();
            getQuotedString(is, ti.params.back().name);
            is >> ti.params.back().min >> ti.params.back().max;
            break;
        }

        if(is.fail()) {
            cout << "stream marked failed after handling property: " << propName << std::endl;
            return is;
        }
        is >> propName;
        
    }
    return is;
}

void TemplateInstrument::clearConfig() {
    envelopes.resize(0);
    params.resize(0);
}

void Instrument::writeBinary(ostream& os) {
    for(auto& param : params) {
        os.put((char)param.value);
    } 
    std::streampos pointerTablePos = os.tellp();
    std::vector<std::streampos> blockPositions;
    for(auto& envelope : envelopes) {
        os.put(0); os.put(0);
    }
    for(auto& envelope : envelopes) {
        blockPositions.emplace_back(os.tellp());
        envelope->writeBinary(os);
    }
    std::streampos currentEnd = os.tellp();
    os.seekp(pointerTablePos);
    for(auto& blockPos : blockPositions) {
        uint16_t offset = blockPos;
        os.put((char) (offset & 0xFF));
        os.put((char) (offset >> 8));
    }
    os.seekp(currentEnd);
}

ostream& operator<<(ostream& os, const Instrument& inst) {
    if(inst.vacant) {
        os << "DELETED" << std::endl;
    } else {
        os << "\"" << inst.name << "\"" << std::endl;
        for(auto& envelope : inst.envelopes) {
            envelope->print(os);
        }
        for(auto& param : inst.params) {
            os << param.value << " ";
        }
    }
    os << std::endl;
    return os;
}

istream& operator>>(istream& is, Instrument& inst) {
    getQuotedString(is, inst.name);
    if(is.fail()) {
        inst.vacant = true;
        is.clear();
        is.unget();
        is >> inst.name;
    } else {
        inst.vacant = false;
        for(auto& envelope : inst.envelopes) {
            envelope->scan(is);
        }
        for(auto& param : inst.params) {
            is >> param.value;
        }
    }
    return is;
}
