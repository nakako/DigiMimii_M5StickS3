//======================================================
// Midi.ino
//
// MIDI送信関係
//
// ・NoteOn
// ・NoteOff
// ・ProgramChange
//
//======================================================


// ------------------------------------------------------
// 音色初期化
// ------------------------------------------------------
void initInstruments() {
  sendProgramChange(0, 0);   // Piano
  sendProgramChange(1, 48);  // Strings
  sendProgramChange(2, 32);  // Bass
  sendProgramChange(3, 89);  // Pad
  sendProgramChange(4, 12);  // Marimba
}


// ------------------------------------------------------
// MIDI関数
// ------------------------------------------------------
void sendNoteOn(byte channel, byte note, byte velocity) {
  MidiSerial.write(0x90 + channel);  // Note On
  MidiSerial.write(note);
  MidiSerial.write(velocity);
}

void sendNoteOff(byte channel, byte note) {
  MidiSerial.write(0x80 + channel);  // Note Off
  MidiSerial.write(note);
  MidiSerial.write(0);
}

void sendProgramChange(byte channel, byte program) {
  MidiSerial.write(0xC0 + channel);  // Program Change
  MidiSerial.write(program);         // 音色番号
}