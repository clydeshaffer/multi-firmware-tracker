#include "SDL_inc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cmath>
#include <time.h>
#include <fstream>
#include <cstring>
#include <filesystem>
#include <vector>
#include <thread>
#include <algorithm>
#include <atomic>
#include <chrono>
#include "whereami/whereami.h"

#include "imgui.h"
#include "implot.h"
#include "imgui/backends/imgui_impl_sdl2.h"
#include "imgui/backends/imgui_impl_sdlrenderer2.h"
#include "imgui/misc/cpp/imgui_stdlib.h"

#include "tinyfd/tinyfiledialogs.h"

#include "audio_coprocessor.h"

#include "channel.h"

#define WINDOW_TITLE "MultiFirmwareTracker for GameTank"

using namespace std;

SDL_Window* mainWindow = NULL;
SDL_Renderer* mainRenderer = NULL;

ImGuiContext* main_imgui_ctx;
ImPlotContext* main_implot_ctx;

AudioCoprocessor* soundcard;

typedef struct song_document_t {
    ChannelTemplate mainChannelTemplate;
    std::vector<Channel> channelStates;
    int playingStepTime;
    int patternLengthInRows;
    int numChannels;
    int songLengthInPatterns;
} song_document_t;

song_document_t currentDocument;

song_document_t instrumentImportDocument;
bool importingInstruments = false;

int selectedSeqRowIdx = 0;
int selectedSeqColIdx = 0;
int selectedPatRowIdx = 0;
int selectedPatColIdx = 0;

#define BIN_EXPORT_FMT_VERSION 0

#define DEFAULT_PATTERN_LENGTH 32
#define DEFAULT_SONG_SPEED 8
bool recording = false;
bool playing = false;
int playingStepTimer = 0;

#define PITCH_TABLE_LENGTH 216
uint8_t pitch_table[PITCH_TABLE_LENGTH] = {
    0x00, 0x4D, 0x00, 0x51, 0x00, 0x56, 0x00, 0x5B, 0x00, 0x61, 0x00, 0x66, 0x00, 0x6C, 0x00, 0x73, 0x00, 0x7A, 0x00, 0x81, 0x00, 0x89, 0x00, 0x91,
    0x00, 0x99, 0x00, 0xA2, 0x00, 0xAC, 0x00, 0xB6, 0x00, 0xC1, 0x00, 0xCD, 0x00, 0xD9, 0x00, 0xE6, 0x00, 0xF3, 0x01, 0x02, 0x01, 0x11, 0x01, 0x21,
    0x01, 0x33, 0x01, 0x45, 0x01, 0x58, 0x01, 0x6D, 0x01, 0x82, 0x01, 0x99, 0x01, 0xB2, 0x01, 0xCB, 0x01, 0xE7, 0x02, 0x04, 0x02, 0x22, 0x02, 0x43,
    0x02, 0x65, 0x02, 0x8A, 0x02, 0xB0, 0x02, 0xD9, 0x03, 0x04, 0x03, 0x32, 0x03, 0x63, 0x03, 0x97, 0x03, 0xCD, 0x04, 0x07, 0x04, 0x44, 0x04, 0x85,
    0x04, 0xCA, 0x05, 0x13, 0x05, 0x60, 0x05, 0xB2, 0x06, 0x09, 0x06, 0x65, 0x06, 0xC6, 0x07, 0x2D, 0x07, 0x9A, 0x08, 0x0E, 0x08, 0x89, 0x09, 0x0B,
    0x09, 0x94, 0x0A, 0x26, 0x0A, 0xC1, 0x0B, 0x64, 0x0C, 0x12, 0x0C, 0xCA, 0x0D, 0x8C, 0x0E, 0x5B, 0x0F, 0x35, 0x10, 0x1D, 0x11, 0x12, 0x12, 0x16,
    0x13, 0x29, 0x14, 0x4D, 0x15, 0x82, 0x16, 0xC9, 0x18, 0x24, 0x19, 0x93, 0x1B, 0x19, 0x1C, 0xB5, 0x1E, 0x6A, 0x20, 0x39, 0x22, 0x24, 0x24, 0x2B,
    0x26, 0x52, 0x28, 0x99, 0x2B, 0x03, 0x2D, 0x92, 0x30, 0x48, 0x33, 0x27, 0x36, 0x31, 0x39, 0x6A, 0x3C, 0xD4, 0x40, 0x72, 0x44, 0x47, 0x48, 0x57,
    0x4C, 0xA4, 0x51, 0x32, 0x56, 0x06, 0x5B, 0x24, 0x60, 0x8F, 0x66, 0x4D, 0x6C, 0x62, 0x72, 0xD4, 0x79, 0xA8, 0x80, 0xE4, 0x88, 0x8E, 0x90, 0xAD};

int keynotes_az[26] = {
    255, 7, 4, 3, 16, 255, 6, 8, 24, 10, 255, 255, 11, 9, 26, 28, 12, 17, 1, 19, 23, 5, 14, 2, 21, 0
};

int keynotes_09[10] = {
    27, 255, 13, 15, 255, 18, 20, 22, 255, 25
};

char const *songFilterPatterns[1] = {"*.mft"};
char const *configFilterPatterns[1] = {"*.ini"};
char const *firmwareFilterPatterns[1] = {"*.bin"};
char const *exportFilterPatterns[1] = {"*.bin"};

int octave = 4;
int selectedInstrumentIdx = 0;

const char* noteNames[] = {
    "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-", "--"
};

void runWriteList(vector<MemWrite> writes) {
    for(auto& mw : writes) {
        soundcard->ram_write(mw.address, mw.value);
    }
}

void playNote(int channel, int note, int instrument) {
    if(currentDocument.mainChannelTemplate.instruments.size() <= instrument) return;
    if(currentDocument.mainChannelTemplate.instruments[instrument].vacant) return;
    vector<int> params;
    params.emplace_back(note);
    params.emplace_back(0);
    auto noteHitWrites = currentDocument.channelStates[channel].processNoteHit(channel, params, instrument);
    auto noteTickWrites = currentDocument.channelStates[channel].processNoteTick(channel);

    runWriteList(noteHitWrites);
    runWriteList(noteTickWrites);
}

void tickChannels() {
    for(int i = 0; i < currentDocument.numChannels; ++i) {
        auto noteTickWrites = currentDocument.channelStates[i].processNoteTick(i);
        runWriteList(noteTickWrites);
    }
}

void silenceAllChannels() {
    for(int i = 0; i < currentDocument.numChannels; ++i) {
        auto silenceWrites = currentDocument.channelStates[i].silence(i);
        runWriteList(silenceWrites);
    }
}

void incrementCursor() {
    ++selectedPatRowIdx;
    if(selectedPatRowIdx >= currentDocument.patternLengthInRows) {
        ++selectedSeqRowIdx;
        if(selectedSeqRowIdx >= currentDocument.songLengthInPatterns) {
            selectedSeqRowIdx = 0;
        }
        selectedPatRowIdx = 0;
    }
}

void decrementCursor() {
    if(selectedPatRowIdx == 0) {
        selectedPatRowIdx = currentDocument.patternLengthInRows;
        if(selectedSeqRowIdx == 0) {
            selectedSeqRowIdx = currentDocument.songLengthInPatterns;
        }
        --selectedSeqRowIdx;
    }
    --selectedPatRowIdx;
}

void tickPlayback() {
    if(playing) {
        playingStepTimer ++;
        if(playingStepTimer >= currentDocument.playingStepTime) {
            playingStepTimer -= currentDocument.playingStepTime;
            for(int col = 0; col < currentDocument.numChannels; ++col) {
                vector<int> te = currentDocument.channelStates[col].patterns.getEvent(currentDocument.channelStates[col].patterns.patternSequence[selectedSeqRowIdx], selectedPatRowIdx);
                if(te[0] != 255) {
                    playNote(col, te[0], te[1]);
                }
            }
            incrementCursor();
        }
    }
}

void musicPlaybackWorkerLoop(std::atomic<bool>& quit) {
    using namespace std::chrono;
    constexpr duration<double> frameDuration(1.0 / 60.0);

    auto nextFrameTime = steady_clock::now();

    while(!quit.load()) {

        tickChannels();
        tickPlayback();

        nextFrameTime += duration_cast<steady_clock::duration>(frameDuration);
        std::this_thread::sleep_until(nextFrameTime);
    }
}

int sprintfNoteName(char* str, int note) {
    return sprintf(str, "%s%01d", noteNames[note % 12], ((int) (note / 12)) - 1);
}

void instrumentRowPopup(int row) {
    if(ImGui::BeginPopupContextItem("instrument_context_menu")) {
        if(ImGui::MenuItem("Remove")) {
            currentDocument.mainChannelTemplate.instruments[row].vacant = true;
        }
        if(ImGui::MenuItem("Duplicate")) {
            currentDocument.mainChannelTemplate.addInstrument(currentDocument.mainChannelTemplate.instruments[row]);
        }
        ImGui::EndPopup();
    }
}

void sequenceRowPopup(int row) {
    if(ImGui::BeginPopupContextItem("row_context_menu")) {
        if(ImGui::MenuItem("Insert Frame")) {
            for(auto& channel : currentDocument.channelStates) {
                int num = channel.patterns.paramPatterns[0].size();
                channel.patterns.addPattern();
                channel.patterns.patternSequence.insert(channel.patterns.patternSequence.begin() + row + 1, num);
            }
            ++currentDocument.songLengthInPatterns;
        }
        if(ImGui::MenuItem("Duplicate")) {
            for(auto& channel : currentDocument.channelStates) {
                int num = channel.patterns.patternSequence[row];
                channel.patterns.patternSequence.insert(channel.patterns.patternSequence.begin() + row, num);
            }
            ++currentDocument.songLengthInPatterns;
        }
        if(ImGui::MenuItem("Clone")) {
            for(auto& channel : currentDocument.channelStates) {
                int num = channel.patterns.paramPatterns[0].size();
                int srcNum = channel.patterns.patternSequence[row];
                channel.patterns.addPatternCopy(srcNum);
                channel.patterns.patternSequence.insert(channel.patterns.patternSequence.begin() + row + 1, num);
            }
            ++currentDocument.songLengthInPatterns;
        }
        if(ImGui::MenuItem("Delete")) {
            for(auto& channel : currentDocument.channelStates) {
                channel.patterns.patternSequence.erase(channel.patterns.patternSequence.begin() + row);
            }
            --currentDocument.songLengthInPatterns;
        }
        ImGui::EndPopup();
    }
}

void DrawSequenceWindow() {
    int move_from, move_to;
    bool do_move = false;

    ImGui::Begin("sequences");

        if(ImGui::Button("-##DecPattern")) {
            if(currentDocument.channelStates[selectedSeqColIdx].patterns.patternSequence[selectedSeqRowIdx]) {
                --currentDocument.channelStates[selectedSeqColIdx].patterns.patternSequence[selectedSeqRowIdx];
            }
        }
        ImGui::SameLine();
        if(ImGui::Button("+##IncPattern")) {
            if(currentDocument.channelStates[selectedSeqColIdx].patterns.patternSequence[selectedSeqRowIdx] >= (currentDocument.channelStates[selectedSeqColIdx].patterns.paramPatterns[0].size() - 1)) {
                currentDocument.channelStates[selectedSeqColIdx].patterns.addPattern();
            }
            ++currentDocument.channelStates[selectedSeqColIdx].patterns.patternSequence[selectedSeqRowIdx];
        }

        if(ImGui::BeginTable("sequenceView", currentDocument.numChannels+2, ImGuiTableFlags_Borders | ImGuiTableFlags_NoHostExtendX | ImGuiTableFlags_SizingFixedFit)) {
            for(int tableRowIdx = 0; tableRowIdx < currentDocument.songLengthInPatterns; ++tableRowIdx) {
                ImGui::PushID(tableRowIdx);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                char label[16];
                char cellLabel[16];
                sprintf(label, "%02x", tableRowIdx);
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));
                ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, ImGui::GetColorU32(ImVec4(0.3f, 0.3f, 0.3f, 1.0f)));
                if(ImGui::Selectable(label, tableRowIdx == selectedSeqRowIdx)) {
                    selectedSeqRowIdx = tableRowIdx;
                }
                if(ImGui::BeginDragDropSource(ImGuiDragDropFlags_None)) {
                    ImGui::SetDragDropPayload("SEQUENCE_ROW", &tableRowIdx, sizeof(int));
                    ImGui::EndDragDropSource();
                }
                if(ImGui::BeginDragDropTarget()) {
                     if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("SEQUENCE_ROW")) {
                        move_from = *(const int*)payload->Data;
                        move_to = tableRowIdx;
                        do_move = true;
                    }
                }
                ImGui::PopStyleColor();
                sequenceRowPopup(tableRowIdx);

                if(tableRowIdx == selectedSeqRowIdx) {
                    ImU32 bg_color = ImGui::GetColorU32(ImVec4(0.3f, 0.3f, 0.7f, 1.0f));
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, bg_color);
                }
                for(int tableColIdx = 0; tableColIdx < currentDocument.numChannels; ++tableColIdx) {
                    ImGui::PushID(tableColIdx);
                    ImGui::TableSetColumnIndex(tableColIdx+1);
                    //ImGui::TextUnformatted("00");
                    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, ImVec4(0.3f, 0.7f, 0.3f, 1.0f));
                    if((tableColIdx == selectedSeqColIdx) && (tableRowIdx == selectedSeqRowIdx)) {
                        ImU32 bg_color = ImGui::GetColorU32(ImVec4(0.3f, 0.7f, 0.3f, 1.0f));
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, bg_color);
                    }
                    sprintf(cellLabel, "%02x", currentDocument.channelStates[tableColIdx].patterns.patternSequence[tableRowIdx]);
                    if(ImGui::Selectable(cellLabel, (tableRowIdx == selectedSeqRowIdx) && (tableColIdx == selectedSeqColIdx))) {
                        selectedSeqRowIdx = tableRowIdx;
                        selectedSeqColIdx = tableColIdx;
                    }
                    ImGui::PopStyleColor();
                    sequenceRowPopup(tableRowIdx);
                    ImGui::PopID();
                }
                ImGui::PopID();
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted("  ");
            ImGui::EndTable();
        }
        ImGui::End();


        if(do_move) {
            for(auto& channel : currentDocument.channelStates) {
                auto row_to_move = channel.patterns.patternSequence[move_from];
                channel.patterns.patternSequence.erase(channel.patterns.patternSequence.begin() + move_from);
                channel.patterns.patternSequence.insert(channel.patterns.patternSequence.begin() + move_to, row_to_move);
            }
        }
}

void DrawInstrumentImportSelector() {
    if(ImGui::Begin("Instrument Importer")) {
        ImGui::Text("Select instruments to import:");
        int selectedCount = 0;
        if(ImGui::BeginChild("importInstruments", ImVec2(0, -32), ImGuiChildFlags_Border)) {
            int id = 0;
            
            for(auto& ins : instrumentImportDocument.mainChannelTemplate.instruments) {
                if(!ins.vacant) {
                    ImGui::PushID(id);
                    ImGui::Checkbox("##selected", &ins.selected);
                    ImGui::SameLine();
                    ImGui::Text("%d - %s", id, ins.name.c_str());
                    ++id;
                    if(ins.selected) {
                        ++selectedCount;
                    }
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
        }
        ImGui::BeginDisabled(selectedCount == 0);
        if(ImGui::Button("Import selected")) {
            for(auto& ins : instrumentImportDocument.mainChannelTemplate.instruments) {
                if(ins.selected) {
                    ins.selected = false;
                    currentDocument.mainChannelTemplate.addInstrument(ins);
                }
            }
            importingInstruments = false;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if(ImGui::Button("Cancel")) {
            importingInstruments = false;
        }
        ImGui::End();
    }
}

void open_song(const char* name, song_document_t* songDoc) {
    if(name == nullptr) return;
    std::ifstream songFileIn(name);
    songFileIn >> songDoc->mainChannelTemplate;

    std::string sectionName;
    while(!songFileIn.eof()) {
        songFileIn >> sectionName;
        if(songFileIn.eof() || songFileIn.fail()) {
            break;
        }
        if(sectionName == "patterns") {
            for(auto& channel : songDoc->channelStates) {
                songFileIn >> channel.patterns;
            }
            songDoc->songLengthInPatterns = songDoc->channelStates[0].patterns.patternSequence.size();
        } else if(sectionName == "speed") {
            songFileIn >> songDoc->playingStepTime;
            printf("speed %d\n", songDoc->playingStepTime);
        } else if(sectionName == "patternLength") {
            songFileIn >> songDoc->patternLengthInRows;
        }
        if(songFileIn.fail()) {
            printf("FAIL?! %s\n", sectionName.c_str());
        }
    }
    songFileIn.close();
}

void save_song(const char* name) {
    if(name == nullptr) return;
    std::ofstream songFileOut(name);
    currentDocument.mainChannelTemplate.exportInstruments(songFileOut);
    songFileOut << "endStruct" << std::endl;
    songFileOut << "patterns" << std::endl;
    for(auto& channel : currentDocument.channelStates) {
        songFileOut << channel.patterns;
    }
    songFileOut << "speed " << currentDocument.playingStepTime << std::endl;
    songFileOut << "patternLength " << currentDocument.patternLengthInRows << std::endl;
    songFileOut.close();
}

void export_song(const char* name) {
	if(name == nullptr) return;
	std::ofstream exportFileOut(name, std::ios::binary);
    exportFileOut.put(BIN_EXPORT_FMT_VERSION);
	exportFileOut.put((char) currentDocument.playingStepTime);
	exportFileOut.put((char) currentDocument.patternLengthInRows);
    exportFileOut.put(0); //reserved
    exportFileOut.put(0); //reserved
    exportFileOut.put(0); //reserved
    exportFileOut.put(0); //reserved
    std::streampos channelPointerTablePos = exportFileOut.tellp();
    std::vector<std::streampos> blockPositions;
    for(auto& channel : currentDocument.channelStates) {
		exportFileOut.put(0); exportFileOut.put(0);
	}

	currentDocument.mainChannelTemplate.writeBinary(exportFileOut);

	for(auto& channel : currentDocument.channelStates) {
        blockPositions.emplace_back(exportFileOut.tellp());
		channel.patterns.writeBinary(exportFileOut, currentDocument.patternLengthInRows);
	}

    std::streampos currentEnd = exportFileOut.tellp();
    exportFileOut.seekp(channelPointerTablePos);
    for(auto& blockPos : blockPositions) {
        uint16_t offset = blockPos;
        exportFileOut.put((char) (offset & 0xFF));
        exportFileOut.put((char) (offset >> 8));
    }
    exportFileOut.seekp(currentEnd);

	exportFileOut.close();
}

void save_firmware_config(const char* name) {
    if(name == nullptr) return;
    std::ofstream fout(name);
    fout << currentDocument.numChannels << std::endl;
    fout << currentDocument.mainChannelTemplate;
    fout << std::endl;
    fout.close();
}

void load_firmware_config(const char* name) {
    if(name == nullptr) return;
    std::ifstream fin(name);

    currentDocument.mainChannelTemplate.clearConfig();

    fin >> currentDocument.numChannels;
    currentDocument.channelStates.clear();
    for(int i = 0; i < currentDocument.numChannels; ++i) {
        currentDocument.channelStates.emplace_back(Channel(currentDocument.mainChannelTemplate));
    }
    fin >> currentDocument.mainChannelTemplate;

    fin.clear();
    fin.seekg(0, std::ios::beg);

    instrumentImportDocument.mainChannelTemplate.clearConfig();

    fin >> instrumentImportDocument.numChannels;
    instrumentImportDocument.channelStates.clear();
    for(int i = 0; i < instrumentImportDocument.numChannels; ++i) {
        instrumentImportDocument.channelStates.emplace_back(Channel(instrumentImportDocument.mainChannelTemplate));
    }
    fin >> instrumentImportDocument.mainChannelTemplate;

    fin.close();
}

int main(int argC, char* argV[]) {

    SDL_Init(SDL_INIT_VIDEO);
	atexit(SDL_Quit);

    mainWindow = SDL_CreateWindow(WINDOW_TITLE, SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1064, 800, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
	mainRenderer = SDL_CreateRenderer(mainWindow, -1, SDL_RENDERER_ACCELERATED);
    main_imgui_ctx = ImGui::CreateContext();

    ImGuiIO& mainImguiIO = ImGui::GetIO();

    char* executableLocation;
    int exePathLength = wai_getExecutablePath(NULL, 0, NULL);
    int exeDirectoryLength;
    executableLocation = (char*) malloc(exePathLength);
    wai_getExecutablePath(executableLocation, exePathLength, &exeDirectoryLength);
    executableLocation[exeDirectoryLength] = 0;

#define DEFAULT_INI_NAME "fm_firmware.ini"
#define DEFAULT_FW_NAME "fm_firmware.bin"
#define IMGUI_INI_NAME "imgui.ini"

    // NOTE the `+ 1` is for the path separator (/)
    char* defaultIniLocation = (char*) malloc(exeDirectoryLength + 1 + sizeof(DEFAULT_INI_NAME));
    char* defaultFwBinLocation = (char*) malloc(exeDirectoryLength + 1 + sizeof(DEFAULT_FW_NAME));
    char* imguiIniLocation = (char*) malloc(exeDirectoryLength + 1 + sizeof(IMGUI_INI_NAME));

    sprintf(defaultIniLocation, "%s/%s", executableLocation, DEFAULT_INI_NAME);
    sprintf(defaultFwBinLocation, "%s/%s", executableLocation, DEFAULT_FW_NAME);
    sprintf(imguiIniLocation, "%s/%s", executableLocation, IMGUI_INI_NAME);

    mainImguiIO.IniFilename = imguiIniLocation;

    main_implot_ctx = ImPlot::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplSDL2_InitForSDLRenderer(mainWindow, mainRenderer);
    ImGui_ImplSDLRenderer2_Init(mainRenderer);

    //Main loop flag
    bool quit = false;
    std::atomic<bool> endMusicThread(false);

    //Event handler
    SDL_Event e;

    load_firmware_config(defaultIniLocation);

    soundcard = new AudioCoprocessor();

    std:ifstream firmware_bin(defaultFwBinLocation, std::ios::binary);
    firmware_bin.read(reinterpret_cast<char*>(soundcard->singleton_acp_state->ram), AUDIO_RAM_SIZE);
    firmware_bin.close();


    currentDocument.patternLengthInRows = DEFAULT_PATTERN_LENGTH;
    currentDocument.playingStepTime = DEFAULT_SONG_SPEED;
    currentDocument.numChannels = 4;
    currentDocument.songLengthInPatterns = 1;

    AudioCoprocessor::singleton_acp_state->isEmulationPaused = false;
    soundcard->register_write(ACP_RESET, 1);
    soundcard->register_write(ACP_RATE, 0xFF);

    uint64_t ticks = SDL_GetTicks64();

    std::thread musicPlaybackThread(musicPlaybackWorkerLoop, std::ref(endMusicThread));

    if(argC > 1) {
        currentDocument.mainChannelTemplate.instruments.resize(0);
        open_song(argV[1], &currentDocument);
    }

    int shift_mask = 0;

    while(!quit) {
        uint64_t lastTicks = ticks;
        ticks = SDL_GetTicks64();
        uint64_t deltaTicks = ticks - lastTicks;
        //Handle events on queue
        while( SDL_PollEvent( &e ) != 0 )
        {
            //User requests quit
            if( e.type == SDL_QUIT )
            {
                quit = true;
            }

            if((e.type == SDL_KEYDOWN) || (e.type == SDL_KEYUP)) {
                int bit = 0;
                if(e.key.keysym.sym == SDLK_LSHIFT) bit = 1;
                if(e.key.keysym.sym == SDLK_RSHIFT) bit = 2;
                shift_mask &= ~bit;
                if(e.type == SDL_KEYDOWN) {
                    shift_mask |= bit;
                }
            }

            if((e.type == SDL_KEYDOWN) && !mainImguiIO.WantTextInput) {

                int noteNum = 255;
                if((e.key.keysym.sym >= SDLK_a) && (e.key.keysym.sym <= SDLK_z)) {
                    noteNum = keynotes_az[e.key.keysym.sym - SDLK_a];
                } else if((e.key.keysym.sym >= SDLK_0) && (e.key.keysym.sym <= SDLK_9)) {
                    noteNum = keynotes_09[e.key.keysym.sym - SDLK_0];
                } else {
                    vector<int> p;
                    if(recording) {
                        switch(e.key.keysym.sym) {
                            case SDLK_DELETE:
                            p.resize(currentDocument.mainChannelTemplate.eventParams.size());
                            p[0] = 255;
                            currentDocument.channelStates[selectedPatColIdx].patterns.writeEvent(p, currentDocument.channelStates[selectedPatColIdx].patterns.patternSequence[selectedSeqRowIdx], selectedPatRowIdx);
                            break;
                            case SDLK_BACKSPACE:
                            if(selectedPatRowIdx > 0) {
                                bool didMove = false;
                                if(!playing) {
                                    if(selectedPatRowIdx >= 0) {
                                        --selectedPatRowIdx;
                                        didMove = true;
                                    }
                                }
                                if(didMove) {
                                    p.resize(currentDocument.mainChannelTemplate.eventParams.size());
                                    p[0] = 255;
                                    currentDocument.channelStates[selectedPatColIdx].patterns.writeEvent(p, currentDocument.channelStates[selectedPatColIdx].patterns.patternSequence[selectedSeqRowIdx], selectedPatRowIdx);
                                }
                            }
                            break;
                        }
                    }
                }
                if(noteNum != 255) {
                    noteNum += (octave+1)*12;
                    if(recording) {
                        vector<int> p;
                        p.resize(currentDocument.mainChannelTemplate.eventParams.size());
                        p[0] = noteNum;
                        p[1] = selectedInstrumentIdx;
                        currentDocument.channelStates[selectedPatColIdx].patterns.writeEvent(p, currentDocument.channelStates[selectedPatColIdx].patterns.patternSequence[selectedSeqRowIdx], selectedPatRowIdx);
                        if(!playing) {
                            incrementCursor();
                        }
                    }
                    playNote(selectedPatColIdx, noteNum, selectedInstrumentIdx);
                }


                switch (e.key.keysym.sym) {
                    case SDLK_DOWN:
                    if(shift_mask != 0) {
                        ++selectedSeqRowIdx;
                        if(selectedSeqRowIdx >= currentDocument.songLengthInPatterns) {
                            selectedSeqRowIdx = 0;
                        }
                    } else {
                        incrementCursor();
                    }
                    
                    break;
                    case SDLK_UP:
                    if(shift_mask != 0) {
                        if(selectedSeqRowIdx == 0) {
                                selectedSeqRowIdx = currentDocument.songLengthInPatterns;
                        }
                        --selectedSeqRowIdx;
                    } else {
                        decrementCursor();
                    }                    
                    break;
                    case SDLK_SPACE:
                    recording = !recording;
                    break;
                    case SDLK_RETURN:
                    playing = !playing;
                    if(playing) {
                        playingStepTimer = 0;
                    } else {
                        silenceAllChannels();
                    }
                    if((shift_mask != 0) && playing) {
                        selectedPatRowIdx = 0;
                    }
                    break;
                    case SDLK_RIGHT:
                    ++selectedPatColIdx;
                    if(selectedPatColIdx == currentDocument.numChannels) {
                        selectedPatColIdx = 0;
                    }
                    break;
                    case SDLK_LEFT:
                     if(selectedPatColIdx == 0) {
                        selectedPatColIdx = currentDocument.numChannels;
                    }
                    --selectedPatColIdx;
                    break;
                    case SDLK_KP_MULTIPLY:
                    if(octave < 8)
                        ++octave;
                    break;
                    case SDLK_KP_DIVIDE:
                    if(octave > 0)
                        --octave;
                    break;
                }
                if(selectedPatRowIdx < 0) selectedPatRowIdx = currentDocument.patternLengthInRows - 1;
                else if(selectedPatRowIdx == currentDocument.patternLengthInRows) selectedPatRowIdx = 0;
            }
            ImGui_ImplSDL2_ProcessEvent(&e);
        }

        ImGui::SetCurrentContext(main_imgui_ctx);
        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("Main", nullptr,
			ImGuiWindowFlags_AlwaysAutoResize |
			ImGuiWindowFlags_NoCollapse |
			ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoBringToFrontOnFocus |
            ImGuiWindowFlags_MenuBar
        );

        if(ImGui::BeginMenuBar()) {
            if(ImGui::BeginMenu("File")) {
                if(ImGui::MenuItem("New Song")) {
                    playing = false;
                    recording = false;
                    silenceAllChannels();
                    load_firmware_config(defaultIniLocation);

                    selectedSeqRowIdx = 0;
                    selectedSeqColIdx = 0;
                    selectedPatRowIdx = 0;
                    selectedPatColIdx = 0;
                    for(auto& channel : currentDocument.channelStates) {
                        channel.patterns.clear(currentDocument.mainChannelTemplate.eventParams.size());
                    }
                    currentDocument.songLengthInPatterns = 1;
                    currentDocument.patternLengthInRows = DEFAULT_PATTERN_LENGTH;
                    currentDocument.playingStepTime = DEFAULT_SONG_SPEED;
                }
                if(ImGui::MenuItem("Open Song")) {
                    playing = false;
                    recording = false;
                    silenceAllChannels();
                    char* songFileToOpen = tinyfd_openFileDialog("Select song file", "", 1, songFilterPatterns, "MultiFirmwareTracker songs", 0);
                    if(songFileToOpen != NULL) {
                        load_firmware_config(defaultIniLocation);
                        selectedSeqRowIdx = 0;
                        selectedSeqColIdx = 0;
                        selectedPatRowIdx = 0;
                        selectedPatColIdx = 0;
                        for(auto& channel : currentDocument.channelStates) {
                                channel.patterns.clear(currentDocument.mainChannelTemplate.eventParams.size());
                        }
                        currentDocument.mainChannelTemplate.instruments.resize(0);
                        open_song(songFileToOpen, &currentDocument);
                    }
                }
                if(ImGui::MenuItem("Save Song")) {
                    playing = false;
                    silenceAllChannels();
                    save_song(tinyfd_saveFileDialog("Save song file", "", 1, songFilterPatterns, "MultiFirmwareTracker songs"));
                }
                if(ImGui::MenuItem("Export Song")) {
                    playing = false;
                    silenceAllChannels();
                    export_song(tinyfd_saveFileDialog("Export song binary", "", 1, exportFilterPatterns, "Binary file"));
                }
                if(ImGui::MenuItem("Import Instruments")) {
                    playing = false;
                    silenceAllChannels();
                    char* songFileToOpen = tinyfd_openFileDialog("Select song file", "", 1, songFilterPatterns, "MultiFirmwareTracker songs", 0);
                    if(songFileToOpen != NULL) {

                        for(auto& channel : instrumentImportDocument.channelStates) {
                                channel.patterns.clear(instrumentImportDocument.mainChannelTemplate.eventParams.size());
                        }
                        instrumentImportDocument.mainChannelTemplate.instruments.resize(0);

                        open_song(songFileToOpen, &instrumentImportDocument);
                        importingInstruments = true;
                    }
                }
                if(ImGui::MenuItem("Exit")) {
                    quit = true;
                }
                ImGui::EndMenu();
            }
            if(ImGui::BeginMenu("Config")) {
                if(ImGui::MenuItem("Load Firmware Config")) {
                    load_firmware_config(tinyfd_openFileDialog("Select config file", "", 1, configFilterPatterns, "MultiFirmwareTracker configs", 0));
                }
                if(ImGui::MenuItem("Save Firmware Config")) {
                    save_firmware_config(tinyfd_saveFileDialog("Save config file", "", 1, configFilterPatterns, "MultiFirmwareTracker configs"));
                }
                if(ImGui::MenuItem("Load Audio Firmware (TODO)")) { 

                }
                ImGui::EndMenu();
            }
            ImGui::EndMenuBar();
        }

        if(playing) {
            if(ImGui::Button("stop")) {
                playing = false;
                silenceAllChannels();
            }
        } else {
            if(ImGui::Button("play")) {
                playing = true;
                playingStepTimer = 0;
            }
        }

        ImGui::SameLine();

        if(recording) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.7f, 0.3f, 0.3f, 1.0f));
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.3f, 0.3f, 0.7f, 1.0f));
        }
        if(ImGui::Button("rec")) {
            recording = !recording;
        }
        ImGui::PopStyleColor();


        ImGui::InputInt("Step Delay", &currentDocument.playingStepTime, 1, 10);
        if(ImGui::InputInt("Rows", &currentDocument.patternLengthInRows, 1, 1)) {
            if(currentDocument.patternLengthInRows < 1) currentDocument.patternLengthInRows = 1;
            if(currentDocument.patternLengthInRows >= 256) currentDocument.patternLengthInRows = 256;
        }

        ImGui::InputInt("Octave", &octave, 1, 1);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));

        if(ImGui::BeginChild("instruments", ImVec2(128, 128), ImGuiChildFlags_Border)) {
            ImGui::TextUnformatted("Instruments");
            ImGui::SameLine();
            if(ImGui::Button("+##AddInstrument")) {
                currentDocument.mainChannelTemplate.addInstrument(currentDocument.mainChannelTemplate.templateInstrument.create());
            }
            int instrIdx = 0;
            for(auto& instrument : currentDocument.mainChannelTemplate.instruments) {
                if(!instrument.vacant) {
                    ImGui::PushID(instrIdx);
                    char name[128];
                    snprintf(name, 128, "%d - %s", instrIdx, instrument.name.c_str());
                    name[127] = 0;
                    if(ImGui::Selectable(name, instrIdx == selectedInstrumentIdx)) {
                        selectedInstrumentIdx = instrIdx;
                    }
                    instrumentRowPopup(instrIdx);
                    ImGui::PopID();

                }
                instrIdx++;
            }
        }
        ImGui::EndChild();


        ImGui::BeginChild("tracks", ImVec2(0, 0), ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY);
        if(ImGui::BeginTable("trackerView", currentDocument.numChannels+1, ImGuiTableFlags_Borders | ImGuiTableFlags_NoHostExtendX | ImGuiTableFlags_SizingFixedFit)) {
            for(int tableRowIdx = 0; tableRowIdx < currentDocument.patternLengthInRows; ++tableRowIdx) {
                ImGui::PushID(tableRowIdx);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                char label[16] = {};
                char cellLabel[64] = {};
                char patfmt[8] = {};
                int paramCnt = currentDocument.mainChannelTemplate.eventParams.size();
                size_t cellLabelOffset = 0;
                sprintf(label, "%02x", tableRowIdx);
                if(ImGui::Selectable(label, tableRowIdx == selectedPatRowIdx, 0)) {
                    selectedPatRowIdx = tableRowIdx;
                }

                if(tableRowIdx == selectedPatRowIdx) {
                    ImU32 bg_color = recording ? ImGui::GetColorU32(ImVec4(0.7f, 0.3f, 0.3f, 1.0f)) : ImGui::GetColorU32(ImVec4(0.3f, 0.3f, 0.7f, 1.0f));
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, bg_color);
                } else if(!(tableRowIdx & 0x7)) {
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(ImVec4(0.2f, 0.2f, 0.2f, 1.0f)));
                }
                for(int tableColIdx = 0; tableColIdx < currentDocument.numChannels; ++tableColIdx) {
                    cellLabelOffset = 0;
                    ImGui::PushID(tableColIdx);
                    ImGui::TableSetColumnIndex(tableColIdx+1);
                    //ImGui::TextUnformatted("--- -- - ---");
                    vector<int> te = currentDocument.channelStates[tableColIdx].patterns.getEvent(currentDocument.channelStates[tableColIdx].patterns.patternSequence[selectedSeqRowIdx], tableRowIdx);
                    if(te[0] == 255) {
                        int wid = currentDocument.mainChannelTemplate.eventParams[0].displayWidth;
                        for(int i = 0; i < wid; ++i) {
                            cellLabel[cellLabelOffset++] = '-';
                        }
                        for(int paramIdx = 1; paramIdx < currentDocument.mainChannelTemplate.eventParams.size(); ++paramIdx) {
                            int wid = currentDocument.mainChannelTemplate.eventParams[paramIdx].displayWidth;
                            cellLabel[cellLabelOffset++] = ' ';
                            for(int i = 0; i < wid; ++i) {
                                cellLabel[cellLabelOffset++] = '-';
                            }

                        }
                    } else {
                        cellLabelOffset = sprintfNoteName(cellLabel, te[0]);
                        for(int paramIdx = 1; paramIdx < paramCnt; ++paramIdx) {
                            sprintf(patfmt, " %%0%dx", currentDocument.mainChannelTemplate.eventParams[paramIdx].displayWidth);
                            cellLabelOffset += sprintf(&cellLabel[cellLabelOffset], patfmt, te[paramIdx]);
                        }
                    }
		    cellLabel[cellLabelOffset] = 0;
                    if((te[0] != 255) && !currentDocument.mainChannelTemplate.instrumentExists(te[1])) {
                        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                    } else {
                        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
                    }
                    if(ImGui::Selectable(cellLabel,  (tableRowIdx == selectedPatRowIdx) && (tableColIdx == selectedPatColIdx), 0)) {
                        selectedPatRowIdx = tableRowIdx;
                        selectedPatColIdx = tableColIdx;

                    }
                    ImGui::PopStyleColor();
                    ImGui::PopID();
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();

        ImGui::End();
        ImGui::PopStyleVar(2);

        ImGui::SetNextWindowCollapsed(true, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(512, 32), ImGuiCond_FirstUseEver);
        ImGui::Begin("firmware config", NULL, ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::TextUnformatted("configure firmware properties here");
        if(ImGui::InputInt("Channels", &currentDocument.numChannels, 1, 1, 0)) {
            if(currentDocument.numChannels < 1) currentDocument.numChannels = 1;
            if(currentDocument.numChannels >= currentDocument.channelStates.size()) {
                currentDocument.channelStates.emplace_back(Channel(currentDocument.mainChannelTemplate));
            }
        }
        currentDocument.mainChannelTemplate.renderConfigUI();
        ImGui::End();

        ImGui::SetNextWindowCollapsed(false, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(512, 64), ImGuiCond_FirstUseEver);
        ImGui::Begin("instrument config", NULL, ImGuiWindowFlags_AlwaysAutoResize);
        if((selectedInstrumentIdx >= 0) && (selectedInstrumentIdx < currentDocument.mainChannelTemplate.instruments.size())) {
            currentDocument.mainChannelTemplate.instruments[selectedInstrumentIdx].renderConfigUI();
        }
        ImGui::End();

        DrawSequenceWindow();

        if(importingInstruments) {
            DrawInstrumentImportSelector();
        }

        ImGui::Render();
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData());
        SDL_RenderPresent(mainRenderer);
    }
    free(defaultIniLocation);
    free(defaultFwBinLocation);
    endMusicThread.store(true);
    if(musicPlaybackThread.joinable()) {
        musicPlaybackThread.join();
    }

    return 0;
}
