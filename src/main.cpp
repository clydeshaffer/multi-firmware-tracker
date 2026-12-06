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

ChannelTemplate mainChannelTemplate;
vector<Channel> channelStates;


int selectedSeqRowIdx = 0;
int selectedSeqColIdx = 0;
int selectedPatRowIdx = 0;
int selectedPatColIdx = 0;
int numChannels = 4;
int songLengthInPatterns = 1;

#define BIN_EXPORT_FMT_VERSION 0

#define DEFAULT_PATTERN_LENGTH 32
#define DEFAULT_SONG_SPEED 15
int patternLengthInRows = DEFAULT_PATTERN_LENGTH;
bool recording = false;
bool playing = false;
int playingStepTimer = 0;
int playingStepTime = DEFAULT_SONG_SPEED;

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
    if(mainChannelTemplate.instruments.size() <= instrument) return;
    if(mainChannelTemplate.instruments[instrument].vacant) return;
    vector<int> params;
    params.emplace_back(note);
    params.emplace_back(0);
    auto noteHitWrites = channelStates[channel].processNoteHit(channel, params, instrument);
    auto noteTickWrites = channelStates[channel].processNoteTick(channel);

    runWriteList(noteHitWrites);
    runWriteList(noteTickWrites);
}

void tickChannels() {
    for(int i = 0; i < numChannels; ++i) {
        auto noteTickWrites = channelStates[i].processNoteTick(i);
        runWriteList(noteTickWrites);
    }
}

void silenceAllChannels() {
    for(int i = 0; i < numChannels; ++i) {
        auto silenceWrites = channelStates[i].silence(i);
        runWriteList(silenceWrites);
    }
}

void incrementCursor() {
    ++selectedPatRowIdx;
    if(selectedPatRowIdx >= patternLengthInRows) {
        ++selectedSeqRowIdx;
        if(selectedSeqRowIdx >= songLengthInPatterns) {
            selectedSeqRowIdx = 0;
        }
        selectedPatRowIdx = 0;
    }
}

void decrementCursor() {
    if(selectedPatRowIdx == 0) {
        selectedPatRowIdx = patternLengthInRows;
        if(selectedSeqRowIdx == 0) {
            selectedSeqRowIdx = songLengthInPatterns;
        }
        --selectedSeqRowIdx;
    }
    --selectedPatRowIdx;
}

void tickPlayback() {
    if(playing) {
        playingStepTimer ++;
        if(playingStepTimer >= playingStepTime) {
            playingStepTimer -= playingStepTime;
            for(int col = 0; col < numChannels; ++col) {
                vector<int> te = channelStates[col].patterns.getEvent(channelStates[col].patterns.patternSequence[selectedSeqRowIdx], selectedPatRowIdx);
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
            mainChannelTemplate.instruments[row].vacant = true;
        }
        if(ImGui::MenuItem("Duplicate")) {
            mainChannelTemplate.addInstrument(mainChannelTemplate.instruments[row]);
        }
        ImGui::EndPopup();
    }
}

void sequenceRowPopup(int row) {
    if(ImGui::BeginPopupContextItem("row_context_menu")) {
        if(ImGui::MenuItem("Insert Frame")) {
            for(auto& channel : channelStates) {
                int num = channel.patterns.paramPatterns[0].size();
                channel.patterns.addPattern();
                channel.patterns.patternSequence.insert(channel.patterns.patternSequence.begin() + row + 1, num);
            }
            ++songLengthInPatterns;
        }
        if(ImGui::MenuItem("Duplicate")) {
            for(auto& channel : channelStates) {
                int num = channel.patterns.patternSequence[row];
                channel.patterns.patternSequence.insert(channel.patterns.patternSequence.begin() + row, num);
            }
            ++songLengthInPatterns;
        }
        if(ImGui::MenuItem("Clone")) {
            for(auto& channel : channelStates) {
                int num = channel.patterns.paramPatterns[0].size();
                int srcNum = channel.patterns.patternSequence[row];
                channel.patterns.addPatternCopy(srcNum);
                channel.patterns.patternSequence.insert(channel.patterns.patternSequence.begin() + row + 1, num);
            }
            ++songLengthInPatterns;
        }
        if(ImGui::MenuItem("Delete")) {
            for(auto& channel : channelStates) {
                channel.patterns.patternSequence.erase(channel.patterns.patternSequence.begin() + row);
            }
            --songLengthInPatterns;
        }
        ImGui::EndPopup();
    }
}

void DrawSequenceWindow() {
    int move_from, move_to;
    bool do_move = false;

    ImGui::Begin("sequences");

        if(ImGui::Button("-##DecPattern")) {
            if(channelStates[selectedSeqColIdx].patterns.patternSequence[selectedSeqRowIdx]) {
                --channelStates[selectedSeqColIdx].patterns.patternSequence[selectedSeqRowIdx];
            }
        }
        ImGui::SameLine();
        if(ImGui::Button("+##IncPattern")) {
            if(channelStates[selectedSeqColIdx].patterns.patternSequence[selectedSeqRowIdx] >= (channelStates[selectedSeqColIdx].patterns.paramPatterns[0].size() - 1)) {
                channelStates[selectedSeqColIdx].patterns.addPattern();
            }
            ++channelStates[selectedSeqColIdx].patterns.patternSequence[selectedSeqRowIdx];
        }

        if(ImGui::BeginTable("sequenceView", numChannels+2, ImGuiTableFlags_Borders | ImGuiTableFlags_NoHostExtendX | ImGuiTableFlags_SizingFixedFit)) {
            for(int tableRowIdx = 0; tableRowIdx < songLengthInPatterns; ++tableRowIdx) {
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
                for(int tableColIdx = 0; tableColIdx < numChannels; ++tableColIdx) {
                    ImGui::PushID(tableColIdx);
                    ImGui::TableSetColumnIndex(tableColIdx+1);
                    //ImGui::TextUnformatted("00");
                    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, ImVec4(0.3f, 0.7f, 0.3f, 1.0f));
                    if((tableColIdx == selectedSeqColIdx) && (tableRowIdx == selectedSeqRowIdx)) {
                        ImU32 bg_color = ImGui::GetColorU32(ImVec4(0.3f, 0.7f, 0.3f, 1.0f));
                        ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg, bg_color);
                    }
                    sprintf(cellLabel, "%02x", channelStates[tableColIdx].patterns.patternSequence[tableRowIdx]);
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
            for(auto& channel : channelStates) {
                auto row_to_move = channel.patterns.patternSequence[move_from];
                channel.patterns.patternSequence.erase(channel.patterns.patternSequence.begin() + move_from);
                channel.patterns.patternSequence.insert(channel.patterns.patternSequence.begin() + move_to, row_to_move);
            }
        }
}

void open_song(const char* name) {
    if(name == nullptr) return;
    std::ifstream songFileIn(name);
    songFileIn >> mainChannelTemplate;

    std::string sectionName;
    while(!songFileIn.eof()) {
        songFileIn >> sectionName;
        if(songFileIn.eof() || songFileIn.fail()) {
            break;
        }
        if(sectionName == "patterns") {
            for(auto& channel : channelStates) {
                songFileIn >> channel.patterns;
            }
            songLengthInPatterns = channelStates[0].patterns.patternSequence.size();
        } else if(sectionName == "speed") {
            songFileIn >> playingStepTime;
        } else if(sectionName == "patternLength") {
            songFileIn >> patternLengthInRows;
        }
    }
    songFileIn.close();
}

void save_song(const char* name) {
    if(name == nullptr) return;
    std::ofstream songFileOut(name);
    mainChannelTemplate.exportInstruments(songFileOut);
    songFileOut << "endStruct" << std::endl;
    songFileOut << "patterns" << std::endl;
    for(auto& channel : channelStates) {
        songFileOut << channel.patterns;
    }
    songFileOut << "speed " << playingStepTime << std::endl;
    songFileOut << "patternLength " << patternLengthInRows << std::endl;
    songFileOut.close();
}

void export_song(const char* name) {
	if(name == nullptr) return;
	std::ofstream exportFileOut(name, std::ios::binary);
    exportFileOut.put(BIN_EXPORT_FMT_VERSION);
	exportFileOut.put((char) playingStepTime);
	exportFileOut.put((char) patternLengthInRows);
    exportFileOut.put(0); //reserved
    exportFileOut.put(0); //reserved
    exportFileOut.put(0); //reserved
    exportFileOut.put(0); //reserved
    std::streampos channelPointerTablePos = exportFileOut.tellp();
    std::vector<std::streampos> blockPositions;
    for(auto& channel : channelStates) {
		exportFileOut.put(0); exportFileOut.put(0);
	}

	mainChannelTemplate.writeBinary(exportFileOut);

	for(auto& channel : channelStates) {
        blockPositions.emplace_back(exportFileOut.tellp());
		channel.patterns.writeBinary(exportFileOut, patternLengthInRows);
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
    fout << numChannels << std::endl;
    fout << mainChannelTemplate;
    fout << std::endl;
    fout.close();
}

void load_firmware_config(const char* name) {
    if(name == nullptr) return;
    std::ifstream fin(name);

    fin >> numChannels;

    for(int i = 0; i < numChannels; ++i) {
        channelStates.emplace_back(Channel(mainChannelTemplate));
    }

    fin >> mainChannelTemplate;
    fin.close();
}

int main(int argC, char* argV[]) {

    SDL_Init(SDL_INIT_VIDEO);
	atexit(SDL_Quit);

    mainWindow = SDL_CreateWindow(WINDOW_TITLE, SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1024, 768, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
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

    free(defaultIniLocation);
    free(defaultFwBinLocation);

    AudioCoprocessor::singleton_acp_state->isEmulationPaused = false;
    soundcard->register_write(ACP_RESET, 1);
    soundcard->register_write(ACP_RATE, 0xFF);

    uint64_t ticks = SDL_GetTicks64();

    std::thread musicPlaybackThread(musicPlaybackWorkerLoop, std::ref(endMusicThread));

    if(argC > 1) {
        open_song(argV[1]);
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
                            p.resize(mainChannelTemplate.eventParams.size());
                            p[0] = 255;
                            channelStates[selectedPatColIdx].patterns.writeEvent(p, channelStates[selectedPatColIdx].patterns.patternSequence[selectedSeqRowIdx], selectedPatRowIdx);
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
                                    p.resize(mainChannelTemplate.eventParams.size());
                                    p[0] = 255;
                                    channelStates[selectedPatColIdx].patterns.writeEvent(p, channelStates[selectedPatColIdx].patterns.patternSequence[selectedSeqRowIdx], selectedPatRowIdx);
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
                        p.resize(mainChannelTemplate.eventParams.size());
                        p[0] = noteNum;
                        p[1] = selectedInstrumentIdx;
                        channelStates[selectedPatColIdx].patterns.writeEvent(p, channelStates[selectedPatColIdx].patterns.patternSequence[selectedSeqRowIdx], selectedPatRowIdx);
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
                        if(selectedSeqRowIdx >= songLengthInPatterns) {
                            selectedSeqRowIdx = 0;
                        }
                    } else {
                        incrementCursor();
                    }
                    
                    break;
                    case SDLK_UP:
                    if(shift_mask != 0) {
                        if(selectedSeqRowIdx == 0) {
                                selectedSeqRowIdx = songLengthInPatterns;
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
                    if(selectedPatColIdx == numChannels) {
                        selectedPatColIdx = 0;
                    }
                    break;
                    case SDLK_LEFT:
                     if(selectedPatColIdx == 0) {
                        selectedPatColIdx = numChannels;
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
                if(selectedPatRowIdx < 0) selectedPatRowIdx = patternLengthInRows - 1;
                else if(selectedPatRowIdx == patternLengthInRows) selectedPatRowIdx = 0;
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
			selectedSeqRowIdx = 0;
			selectedSeqColIdx = 0;
			selectedPatRowIdx = 0;
			selectedPatColIdx = 0;
			for(auto& channel : channelStates) {
				channel.patterns.clear(mainChannelTemplate.eventParams.size());
			}
			mainChannelTemplate.instruments.resize(0);
			songLengthInPatterns = 1;
			patternLengthInRows = DEFAULT_PATTERN_LENGTH;
                }
                if(ImGui::MenuItem("Open Song")) {
		    selectedSeqRowIdx = 0;
		    selectedSeqColIdx = 0;
		    selectedPatRowIdx = 0;
		    selectedPatColIdx = 0;
		    for(auto& channel : channelStates) {
    				channel.patterns.clear(mainChannelTemplate.eventParams.size());
		     }
                    mainChannelTemplate.instruments.resize(0);
                    open_song(tinyfd_openFileDialog("Select song file", "", 1, songFilterPatterns, "MultiFirmwareTracker songs", 0));
                }
                if(ImGui::MenuItem("Save Song")) {
                    save_song(tinyfd_saveFileDialog("Save song file", "", 1, songFilterPatterns, "MultiFirmwareTracker songs"));
                }
                if(ImGui::MenuItem("Export Song")) {
                    export_song(tinyfd_saveFileDialog("Export song binary", "", 1, exportFilterPatterns, "Binary file"));
                }
                if(ImGui::MenuItem("Exit")) {
                    quit = true;
                }
                ImGui::EndMenu();
            }
            if(ImGui::BeginMenu("Config")) {
                if(ImGui::MenuItem("Save Firmware Config")) {
                    load_firmware_config(tinyfd_openFileDialog("Select config file", "", 1, configFilterPatterns, "MultiFirmwareTracker configs", 0));
                }
                if(ImGui::MenuItem("Load Firmware Config")) {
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


        ImGui::InputInt("Step Delay", &playingStepTime, 1, 10);
        if(ImGui::InputInt("Rows", &patternLengthInRows, 1, 1)) {
            if(patternLengthInRows < 1) patternLengthInRows = 1;
            if(patternLengthInRows >= 256) patternLengthInRows = 256;
        }

        ImGui::InputInt("Octave", &octave, 1, 1);

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 1.0f));

        if(ImGui::BeginChild("instruments", ImVec2(128, 128), ImGuiChildFlags_Border)) {
            ImGui::TextUnformatted("Instruments");
            ImGui::SameLine();
            if(ImGui::Button("+##AddInstrument")) {
                mainChannelTemplate.addInstrument(mainChannelTemplate.templateInstrument.create());
            }
            int instrIdx = 0;
            for(auto& instrument : mainChannelTemplate.instruments) {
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
        if(ImGui::BeginTable("trackerView", numChannels+1, ImGuiTableFlags_Borders | ImGuiTableFlags_NoHostExtendX | ImGuiTableFlags_SizingFixedFit)) {
            for(int tableRowIdx = 0; tableRowIdx < patternLengthInRows; ++tableRowIdx) {
                ImGui::PushID(tableRowIdx);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                char label[16] = {};
                char cellLabel[64] = {};
                char patfmt[8] = {};
                int paramCnt = mainChannelTemplate.eventParams.size();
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
                for(int tableColIdx = 0; tableColIdx < numChannels; ++tableColIdx) {
                    cellLabelOffset = 0;
                    ImGui::PushID(tableColIdx);
                    ImGui::TableSetColumnIndex(tableColIdx+1);
                    //ImGui::TextUnformatted("--- -- - ---");
                    vector<int> te = channelStates[tableColIdx].patterns.getEvent(channelStates[tableColIdx].patterns.patternSequence[selectedSeqRowIdx], tableRowIdx);
                    if(te[0] == 255) {
                        int wid = mainChannelTemplate.eventParams[0].displayWidth;
                        for(int i = 0; i < wid; ++i) {
                            cellLabel[cellLabelOffset++] = '-';
                        }
                        for(int paramIdx = 1; paramIdx < mainChannelTemplate.eventParams.size(); ++paramIdx) {
                            int wid = mainChannelTemplate.eventParams[paramIdx].displayWidth;
                            cellLabel[cellLabelOffset++] = ' ';
                            for(int i = 0; i < wid; ++i) {
                                cellLabel[cellLabelOffset++] = '-';
                            }

                        }
                    } else {
                        cellLabelOffset = sprintfNoteName(cellLabel, te[0]);
                        for(int paramIdx = 1; paramIdx < paramCnt; ++paramIdx) {
                            sprintf(patfmt, " %%0%dx", mainChannelTemplate.eventParams[paramIdx].displayWidth);
                            cellLabelOffset += sprintf(&cellLabel[cellLabelOffset], patfmt, te[paramIdx]);
                        }
                    }
		    cellLabel[cellLabelOffset] = 0;
                    if((te[0] != 255) && !mainChannelTemplate.instrumentExists(te[1])) {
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
        if(ImGui::InputInt("Channels", &numChannels, 1, 1, 0)) {
            if(numChannels < 1) numChannels = 1;
            if(numChannels >= channelStates.size()) {
                channelStates.emplace_back(Channel(mainChannelTemplate));
            }
        }
        mainChannelTemplate.renderConfigUI();
        ImGui::End();

        ImGui::SetNextWindowCollapsed(false, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImVec2(512, 64), ImGuiCond_FirstUseEver);
        ImGui::Begin("instrument config", NULL, ImGuiWindowFlags_AlwaysAutoResize);
        if((selectedInstrumentIdx >= 0) && (selectedInstrumentIdx < mainChannelTemplate.instruments.size())) {
            mainChannelTemplate.instruments[selectedInstrumentIdx].renderConfigUI();
        }
        ImGui::End();

        DrawSequenceWindow();

        ImGui::Render();
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData());
        SDL_RenderPresent(mainRenderer);
    }
    endMusicThread.store(true);
    if(musicPlaybackThread.joinable()) {
        musicPlaybackThread.join();
    }

    return 0;
}
