/*
 * Copyright (c) 2024-2024 Belledonne Communications SARL.
 *
 * This file is part of mediastreamer2
 * (see https://gitlab.linphone.org/BC/public/mediastreamer2).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as
 * published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "mediastreamer2_tester.h"
#include "mediastreamer2_tester_private.h"

#include "smff/smff.h"

using namespace mediastreamer;
using namespace std;

string testerRandomFileName(const std::string &name, const std::string &extension) {
	string fileName;
	char *random_filename = ms_tester_get_random_filename(name.c_str(), extension.c_str());
	char *file = bc_tester_file(random_filename);
	fileName = file;
	bc_free(random_filename);
	bc_free(file);
	return fileName;
}

static void write_and_read(void) {
	string fileName = testerRandomFileName("basic-", ".smff");
	SMFF::FileWriter fw;
	int i;
	const int numAudioRecords = 10;

	BC_ASSERT_TRUE(fw.open(fileName, false) == 0);

	BC_ASSERT_TRUE(bctbx_file_exist(fileName.c_str()) == 0);

	TrackWriterInterface &tw = fw.addTrack(0, "opus", TrackInterface::MediaType::Audio, 48000, 2).value();
	for (i = 0; i < numAudioRecords; ++i) {
		RecordInterface rec;
		ostringstream ostr;
		ostr << "buffer-" << i;
		string tmp = ostr.str();
		rec.timestamp = i;
		rec.data.inputBuffer = (const uint8_t *)tmp.c_str();
		rec.size = tmp.size();
		tw.addRecord(rec);
	}
	fw.close();

	SMFF::FileReader fr;
	BC_ASSERT_TRUE(fr.open(fileName) == 0);
	auto trackReaderList = fr.getTrackReaders();
	if (BC_ASSERT_TRUE(trackReaderList.size() == 1)) {
		TrackReaderInterface &tr = trackReaderList.front();
		BC_ASSERT_STRING_EQUAL(tr.getCodec().c_str(), "opus");
		BC_ASSERT_EQUAL(tr.getClockRate(), 48000, int, "%i");
		BC_ASSERT_EQUAL(tr.getChannels(), 2, int, "%i");
		BC_ASSERT_TRUE(tr.getType() == TrackInterface::MediaType::Audio);

		for (i = 0; i < numAudioRecords; ++i) {
			RecordInterface rec;
			uint8_t buffer[40];
			ostringstream ostr;
			ostr << "buffer-" << i;
			rec.timestamp = i;
			BC_ASSERT_TRUE(tr.read(rec));
			BC_ASSERT_EQUAL((int)rec.size, (int)ostr.str().size(), int, "%i");
			rec.data.outputBuffer = buffer;
			rec.size = sizeof(buffer);
			BC_ASSERT_TRUE(tr.read(rec));
			BC_ASSERT_EQUAL((int)rec.size, (int)ostr.str().size(), int, "%i");
			BC_ASSERT_TRUE(memcmp(rec.data.outputBuffer, ostr.str().c_str(), rec.size) == 0);
			tr.next();
		}
	}
	fr.close();
}

static void two_synchronized_tracks(void) {
	string fileName = testerRandomFileName("2tracks-", ".smff");
	SMFF::FileWriter fw;

	BC_ASSERT_TRUE(fw.open(fileName, false) == 0);

	BC_ASSERT_TRUE(bctbx_file_exist(fileName.c_str()) == 0);

	// will throw exception if the tracks are not returned.
	TrackWriterInterface &tw1 = fw.addTrack(0, "opus", TrackInterface::MediaType::Audio, 48000, 2).value();
	TrackWriterInterface &tw2 = fw.addTrack(1, "H265", TrackInterface::MediaType::Video, 90000, 1).value();

	fw.synchronizeTracks();

	RecordInterface rec;

	rec.timestamp = 4800;
	rec.data.inputBuffer = (const uint8_t *)"abcd";
	rec.size = 4;
	tw1.addRecord(rec);

	rec.timestamp = 1234000;
	rec.data.inputBuffer = (const uint8_t *)"efghijkl";
	rec.size = 8;
	tw2.addRecord(rec);

	fw.synchronizeTracks();

	rec.timestamp = 7000;
	rec.data.inputBuffer = (const uint8_t *)"xyz0";
	rec.size = 4;
	tw1.addRecord(rec);
	rec.timestamp = 7000 + 24000;
	rec.data.inputBuffer = (const uint8_t *)"dodo";
	rec.size = 4;
	tw1.addRecord(rec);

	rec.timestamp = 28000;
	rec.data.inputBuffer = (const uint8_t *)"efghijkl";
	rec.size = 8;
	tw2.addRecord(rec);

	rec.timestamp = 38000;
	rec.data.inputBuffer = (const uint8_t *)"gnagnagn";
	rec.size = 8;
	tw2.addRecord(rec);

	fw.close();

	SMFF::FileReader fr;
	BC_ASSERT_TRUE(fr.open(fileName) == 0);
	auto trackReaderList = fr.getTrackReaders();
	BC_ASSERT_EQUAL((int)trackReaderList.size(), 2, int, "%i");
	if (trackReaderList.size() >= 2) {
		TrackReaderInterface &tr1 = trackReaderList.front();
		TrackReaderInterface &tr2 = trackReaderList.back();
		BC_ASSERT_STRING_EQUAL(tr1.getCodec().c_str(), "opus");
		BC_ASSERT_EQUAL(tr1.getClockRate(), 48000, int, "%i");
		BC_ASSERT_EQUAL(tr1.getChannels(), 2, int, "%i");
		BC_ASSERT_TRUE(tr1.getType() == TrackInterface::MediaType::Audio);

		BC_ASSERT_STRING_EQUAL(tr2.getCodec().c_str(), "H265");
		BC_ASSERT_EQUAL(tr2.getClockRate(), 90000, int, "%i");
		BC_ASSERT_EQUAL(tr2.getChannels(), 1, int, "%i");
		BC_ASSERT_TRUE(tr2.getType() == TrackInterface::MediaType::Video);

		RecordInterface rec;
		rec.timestamp = 0;
		BC_ASSERT_TRUE(tr1.read(rec));
		BC_ASSERT_EQUAL((int)rec.size, 4, int, "%i");
		BC_ASSERT_TRUE(rec.timestamp == 0);
		tr1.next();

		rec = {};
		rec.timestamp = 0;
		BC_ASSERT_TRUE(tr2.read(rec));
		BC_ASSERT_EQUAL((int)rec.size, 8, int, "%i");
		BC_ASSERT_TRUE(rec.timestamp == 0);
		tr2.next();

		rec = {};
		rec.timestamp = 2000;
		BC_ASSERT_FALSE(tr1.read(rec));

		rec = {};
		rec.timestamp = 4800;
		BC_ASSERT_TRUE(tr1.read(rec));
		BC_ASSERT_TRUE(rec.timestamp == 4800);
		tr1.next();

		rec.timestamp = 12000;
		BC_ASSERT_FALSE(tr1.read(rec));

		rec.timestamp = 4800 + 24000;
		BC_ASSERT_TRUE(tr1.read(rec));
		BC_ASSERT_TRUE(rec.timestamp == 4800 + 24000);
		tr1.next();

		rec = {};
		rec.timestamp = 15000;
		BC_ASSERT_FALSE(tr2.read(rec));

		rec.timestamp = 45000 + 9000;
		BC_ASSERT_TRUE(tr2.read(rec));
		BC_ASSERT_EQUAL((int)rec.size, 8, int, "%i");
		BC_ASSERT_TRUE(rec.timestamp == 54000);
		tr2.next();

		rec = {};
		rec.timestamp = 60000;
		BC_ASSERT_FALSE(tr2.read(rec));

		rec.timestamp = 64000;
		BC_ASSERT_TRUE(tr2.read(rec));
		BC_ASSERT_EQUAL((int)rec.size, 8, int, "%i");
		BC_ASSERT_TRUE(rec.timestamp == 64000);
	}
	fr.close();
}

static void _write_append_and_read(bool withEmptyTrack) {
	string fileName = testerRandomFileName("append-", ".smff");
	SMFF::FileWriter fw;
	int i;
	const int numAudioRecords = 10;
	const int numAdditionalRecords = 20;

	BC_ASSERT_TRUE(fw.open(fileName, false) == 0);

	BC_ASSERT_TRUE(bctbx_file_exist(fileName.c_str()) == 0);

	TrackWriterInterface &tw = fw.addTrack(0, "opus", TrackInterface::MediaType::Audio, 48000, 2).value();
	for (i = 0; i < numAudioRecords; ++i) {
		RecordInterface rec;
		ostringstream ostr;
		ostr << "buffer-" << i;
		string tmp = ostr.str();
		rec.timestamp = i;
		rec.data.inputBuffer = (const uint8_t *)tmp.c_str();
		rec.size = tmp.size();
		tw.addRecord(rec);
	}
	if (withEmptyTrack) {
		auto otherTrack = fw.addTrack(1, "av1", TrackInterface::MediaType::Video, 90000, 1);
		BC_ASSERT_TRUE(otherTrack.has_value());
	}
	fw.close();

	/* Reopen with a FileWriter in append mode */
	SMFF::FileWriter fw2;

	BC_ASSERT_TRUE(fw2.open(fileName, true) == 0);
	auto tw2 = fw2.getTrackByID(0);
	if (BC_ASSERT_TRUE(tw2.has_value())) {
		for (i = numAudioRecords; i < numAdditionalRecords; ++i) {
			RecordInterface rec;
			ostringstream ostr;
			ostr << "buffer-" << i;
			string tmp = ostr.str();
			rec.timestamp = i;
			rec.data.inputBuffer = (const uint8_t *)tmp.c_str();
			rec.size = tmp.size();
			tw2.value().get().addRecord(rec);
		}
	}
	if (withEmptyTrack) {
		/*empty track must still be present, and add something to it*/
		auto tw2other = fw2.getTrackByID(1);
		if (BC_ASSERT_TRUE(tw2other.has_value())) {
			RecordInterface rec;
			rec.timestamp = 0;
			rec.data.inputBuffer = (const uint8_t *)"hello";
			rec.size = 5;
			tw2other.value().get().addRecord(rec);
		}
	}
	fw2.close();

	SMFF::FileReader fr;
	BC_ASSERT_TRUE(fr.open(fileName) == 0);
	auto trackReaderList = fr.getTrackReaders();
	if (BC_ASSERT_TRUE(trackReaderList.size() == (withEmptyTrack ? 2 : 1))) {
		TrackReaderInterface &tr = trackReaderList.front();
		BC_ASSERT_STRING_EQUAL(tr.getCodec().c_str(), "opus");
		BC_ASSERT_EQUAL(tr.getClockRate(), 48000, int, "%i");
		BC_ASSERT_EQUAL(tr.getChannels(), 2, int, "%i");
		BC_ASSERT_TRUE(tr.getType() == TrackInterface::MediaType::Audio);
		BC_ASSERT_EQUAL((int)dynamic_cast<SMFF::TrackReader &>(tr).getNumRecords(), numAdditionalRecords, int, "%i");

		for (i = 0; i < numAdditionalRecords; ++i) {
			RecordInterface rec;
			uint8_t buffer[40];
			ostringstream ostr;
			ostr << "buffer-" << i;
			rec.timestamp = i;
			BC_ASSERT_TRUE(tr.read(rec));
			BC_ASSERT_EQUAL((int)rec.size, (int)ostr.str().size(), int, "%i");
			rec.data.outputBuffer = buffer;
			rec.size = sizeof(buffer);
			BC_ASSERT_TRUE(tr.read(rec));
			BC_ASSERT_EQUAL((int)rec.size, (int)ostr.str().size(), int, "%i");
			BC_ASSERT_TRUE(memcmp(rec.data.outputBuffer, ostr.str().c_str(), rec.size) == 0);
			tr.next();
		}
		if (withEmptyTrack) {
			TrackReaderInterface &tr2 = trackReaderList.back();
			BC_ASSERT_STRING_EQUAL(tr2.getCodec().c_str(), "av1");
			BC_ASSERT_EQUAL(tr2.getClockRate(), 90000, int, "%i");
			BC_ASSERT_EQUAL(tr2.getChannels(), 1, int, "%i");
			BC_ASSERT_TRUE(tr2.getType() == TrackInterface::MediaType::Video);
			RecordInterface rec;
			uint8_t buffer[40];
			rec.data.outputBuffer = buffer;
			rec.size = sizeof(buffer);
			if (BC_ASSERT_TRUE(tr2.read(rec))) {
				BC_ASSERT_EQUAL((int)rec.size, 5, int, "%i");
				BC_ASSERT_TRUE(memcmp(rec.data.outputBuffer, "hello", 5) == 0);
			}
		}
	}
	fr.close();
}

static void write_append_and_read(void) {
	_write_append_and_read(false);
}

static void append_with_empty_track(void) {
	_write_append_and_read(true);
}

/* A valid zlib stored block whose Adler-32 trailer crosses the reader's
 * 256-byte input boundary. Construct it explicitly so the test is independent
 * of the compressor version and does not rely on timing or random payloads. */
static void compressed_metadata_boundary(void) {
	constexpr unsigned records = 61;
	auto append32 = [](vector<uint8_t> &bytes, uint32_t value) {
		for (int shift = 24; shift >= 0; shift -= 8)
			bytes.push_back(static_cast<uint8_t>(value >> shift));
	};
	for (int variant = 0; variant < 3; ++variant) {
		string name = testerRandomFileName("metadata-boundary-", ".smff");
		vector<uint8_t> metadata(16, 0);
		memcpy(metadata.data(), "opus", 4);
		metadata.push_back(static_cast<uint8_t>(TrackInterface::MediaType::Audio));
		metadata.push_back(2); // channels
		metadata.push_back(0); // track ID
		metadata.push_back(0); // reserved
		append32(metadata, 48000);
		append32(metadata, records);
		for (unsigned i = 0; i < records; ++i) {
			append32(metadata, i * 960); // timestamp
			append32(metadata, i); // data offset
			append32(metadata, 1); // data length
		}
		if (variant == 1) metadata.push_back(0); // partial next track descriptor
		vector<uint8_t> file{'S', 'M', 'F', 'F'};
		append32(file, 0); // version
		append32(file, 16 + records); // metadata offset
		append32(file, 16); // data offset
		for (unsigned i = 0; i < records; ++i) file.push_back(static_cast<uint8_t>(i));

		const uint16_t len = static_cast<uint16_t>(metadata.size());
		const uint16_t nlen = static_cast<uint16_t>(~len);
		// Zlib header and final, uncompressed DEFLATE block.
		file.insert(file.end(), {0x78, 0x01, 0x01, static_cast<uint8_t>(len),
		                         static_cast<uint8_t>(len >> 8), static_cast<uint8_t>(nlen),
		                         static_cast<uint8_t>(nlen >> 8)});
		file.insert(file.end(), metadata.begin(), metadata.end());
		uint32_t a = 1, b = 0;
		for (uint8_t byte : metadata) {
			a = (a + byte) % 65521;
			b = (b + a) % 65521;
		}
		append32(file, (b << 16) | a);
		if (variant == 2) file.pop_back(); // truncated checksum

		auto *fp = bctbx_file_open(bctbx_vfs_get_default(), name.c_str(), "w");
		if (!BC_ASSERT_PTR_NOT_NULL(fp)) continue;
		bool written = bctbx_file_write2(fp, file.data(), file.size()) == static_cast<ssize_t>(file.size());
		bctbx_file_close(fp);
		if (BC_ASSERT_TRUE(written)) {
			SMFF::FileReader reader;
			int result = reader.open(name);
			if (variant == 0) {
				if (BC_ASSERT_TRUE(result == 0)) {
					auto tracks = reader.getTrackReaders();
					if (BC_ASSERT_TRUE(tracks.size() == 1)) {
						auto &track = dynamic_cast<SMFF::TrackReader &>(tracks.front().get());
						BC_ASSERT_EQUAL(track.getNumRecords(), (size_t)records, size_t, "%zu");
						BC_ASSERT_EQUAL(track.getChannels(), 2, int, "%i");
					}
				}
			} else {
				BC_ASSERT_TRUE(result != 0);
			}
			reader.close();
		}
		remove(name.c_str());
	}
}

#ifdef VIDEO_ENABLED
/* Synthetic NAL units test recorder gating and parameter-set retention, not
 * bitstream decoding. No external H264/H265 codec plugin is needed. */
static void smff_video_segment_gate(bool h265) {
	const string name = testerRandomFileName("video-gate-", ".smff");
	MSFactory *factory = ms_tester_factory_new();
	MSFilter *source = ms_factory_create_filter(factory, MS_FILE_PLAYER_ID);
	MSFilter *recorder = ms_factory_create_filter(factory, MS_SMFF_RECORDER_ID);
	MSTicker ticker{};
	ticker.interval = 10;
	if (BC_ASSERT_PTR_NOT_NULL(source) && BC_ASSERT_PTR_NOT_NULL(recorder)) {
		MSPinFormat fmt{};
		MSVideoSize size{352, 288};
		fmt.pin = 0;
		fmt.fmt = ms_factory_get_video_format(factory, h265 ? "H265" : "H264", size, 15.f, nullptr);
		BC_ASSERT_EQUAL(ms_filter_call_method(recorder, MS_FILTER_SET_INPUT_FMT, &fmt), 0, int, "%d");
		ms_filter_link(source, 0, recorder, 0);
		ms_filter_preprocess(recorder, &ticker);
		uint16_t seq = 0;
		uint32_t timestamp = 0;
		auto send = [&](const vector<uint8_t> &bytes) {
			mblk_t *m = allocb(bytes.size(), 0);
			memcpy(m->b_wptr, bytes.data(), bytes.size());
			m->b_wptr += bytes.size();
			mblk_set_timestamp_info(m, timestamp += 3000);
			mblk_set_cseq(m, seq++);
			mblk_set_marker_info(m, TRUE);
			ms_queue_put(recorder->inputs[0], m);
			ticker.time += ticker.interval;
			ms_filter_process(recorder);
		};
		vector<uint8_t> expected = h265 ? vector<uint8_t>{32, 33, 34, 19, 1} : vector<uint8_t>{7, 8, 5, 1};
		for (int segment = 0; segment < 2; ++segment) {
			if (!BC_ASSERT_TRUE(ms_filter_call_method(recorder, MS_RECORDER_OPEN, (void *)name.c_str()) == 0)) break;
			if (!BC_ASSERT_TRUE(ms_filter_call_method_noarg(recorder, MS_RECORDER_START) == 0)) {
				ms_filter_call_method_noarg(recorder, MS_RECORDER_CLOSE);
				break;
			}
			if (h265) {
				send({2, 1, 0x80});  // inter picture before random-access point
				send({64, 1, 0x80}); // VPS
				send({66, 1, 0x80}); // SPS
				send({68, 1, 0x80}); // PPS
				send({38, 1, 0x80}); // IDR_W_RADL
				send({2, 1, 0x81});
			} else {
				send({0x41, 0x80});
				send({0x67, 0x42, 0, 0x1e, 0x80}); // SPS ID 0
				send({0x68, 0xc0}); // PPS ID 0
				send({0x65, 0x80});
				send({0x41, 0x81});
			}
			BC_ASSERT_EQUAL(ms_filter_call_method_noarg(recorder, MS_RECORDER_CLOSE), 0, int, "%d");
			SMFF::FileReader reader;
			if (BC_ASSERT_TRUE(reader.open(name) == 0)) {
				auto video = reader.getMainTrack(TrackInterface::MediaType::Video);
				if (BC_ASSERT_TRUE(video.has_value())) {
					auto &track = dynamic_cast<SMFF::TrackReader &>(video.value().get());
					vector<uint8_t> types;
					for (size_t i = 0; i < track.getNumRecords(); ++i) {
						RecordInterface rec{};
						rec.timestamp = UINT32_MAX;
						if (!BC_ASSERT_TRUE(track.read(rec))) break;
						vector<uint8_t> bytes(rec.size);
						rec.data.outputBuffer = bytes.data();
						if (!BC_ASSERT_TRUE(track.read(rec)) || bytes.empty()) break;
						types.push_back(h265 ? ((bytes[0] >> 1) & 63) : (bytes[0] & 31));
						track.next();
					}
					vector<uint8_t> all;
					for (int i = 0; i <= segment; ++i) all.insert(all.end(), expected.begin(), expected.end());
					ms_message("SMFF %s synthetic gate segment %d: stored %zu NAL units, expected %zu",
					           h265 ? "H265" : "H264", segment + 1, types.size(), all.size());
					BC_ASSERT_EQUAL(types.size(), all.size(), size_t, "%zu");
					BC_ASSERT_TRUE(types == all);
				}
			}
			reader.close();
		}
		ms_filter_postprocess(recorder);
		ms_filter_unlink(source, 0, recorder, 0);
	}
	if (source) ms_filter_destroy(source);
	if (recorder) ms_filter_destroy(recorder);
	ms_factory_destroy(factory);
	remove(name.c_str());
}
static void h264_smff_segment_gate(void) { smff_video_segment_gate(false); }
static void h265_smff_segment_gate(void) { smff_video_segment_gate(true); }
#endif

static test_t tests[] = {
#ifdef VIDEO_ENABLED
                         TEST_NO_TAG("H264 synthetic segment gate", h264_smff_segment_gate),
                         TEST_NO_TAG("H265 synthetic segment gate", h265_smff_segment_gate),
#endif
                         TEST_NO_TAG("Compressed metadata boundary", compressed_metadata_boundary),
                         TEST_NO_TAG("Write and read", write_and_read),
                         TEST_NO_TAG("With 2 synchronized tracks.", two_synchronized_tracks),
                         TEST_NO_TAG("Write, append, and read", write_append_and_read),
                         TEST_NO_TAG("Append with empty track", append_with_empty_track)};

test_suite_t smff_test_suite = {"Simple Multimedia File Format",  NULL,  NULL, NULL, NULL,
                                sizeof(tests) / sizeof(tests[0]), tests, 0};
