// ThunderMan - save states: per-component field walks and the file container
#include "core/saturn.h"
#include "core/state.h"

extern "C" {
size_t tm_m68k_state_size(void);
void tm_m68k_state_save(void* dst);
void tm_m68k_state_load(const void* src);
}

namespace thunder {

void Sh2::sync_state(StateIO& io) {
    io.section(fourcc("SH2 "));
    io.arr(r);
    io.pod(sr); io.pod(gbr); io.pod(vbr); io.pod(mach); io.pod(macl); io.pod(pr); io.pod(pc);
    io.pod(enabled); io.pod(sleeping); io.pod(total_cycles); io.pod(cycle_budget);
    io.pod(branched_); io.pod(in_slot_);
    io.pod(irl_level_); io.pod(irl_vector_); io.pod(onchip_level_); io.pod(onchip_vector_);
    io.arr(cache_data_); io.pod(ccr_);
    io.pod(ipra_); io.pod(iprb_); io.pod(vcra_); io.pod(vcrb_); io.pod(vcrc_); io.pod(vcrd_);
    io.pod(vcrwdt_); io.pod(icr_); io.pod(vcrdiv_); io.arr(vcrdma_);
    io.pod(dvsr_); io.pod(dvcr_); io.pod(dvdnth_); io.pod(dvdntl_);
    io.pod(frt_tier_); io.pod(frt_ftcsr_); io.pod(frt_tcr_); io.pod(frt_tocr_); io.pod(frt_temp_);
    io.pod(frt_frc_); io.pod(frt_ocra_); io.pod(frt_ocrb_); io.pod(frt_icr_); io.pod(frt_frac_);
    io.pod(wtcsr_); io.pod(wtcnt_); io.pod(rstcsr_);
    io.arr(dma_sar_); io.arr(dma_dar_); io.arr(dma_tcr_); io.arr(dma_chcr_); io.pod(dmaor_); io.arr(drcr_);
    io.arr(bsc_); io.pod(sbycr_);
}

void Scu::sync_state(StateIO& io) {
    io.section(fourcc("SCU "));
    io.pod(ims); io.pod(ist);
    io.arr(dma_);
    io.pod(t0c_); io.pod(t1s_); io.pod(t1md_); io.pod(line_counter_);
    io.pod(asr0_); io.pod(asr1_); io.pod(aref_); io.pod(rsel_); io.pod(aiack_);
    io.pod(dsp_ppaf_); io.pod(dsp_pda_); io.arr(dsp_prog_); io.arr(dsp_data_);
    io.pod(dsp_ram_page_); io.pod(dsp_ram_addr_);
}

void Smpc::sync_state(StateIO& io) {
    io.section(fourcc("SMPC"));
    io.arr(pad); io.pod(clock_352);
    io.arr(ireg_); io.arr(oreg_);
    io.pod(comreg_); io.pod(sr_); io.pod(sf_);
    io.arr(pdr_); io.arr(ddr_); io.pod(iosel_); io.pod(exle_);
    io.pod(pending_cmd_); io.pod(delay_); io.pod(intback_more_);
}

void Vdp1::sync_state(StateIO& io) {
    io.section(fourcc("VDP1"));
    io.fixed(vram_); io.fixed(fb_[0]); io.fixed(fb_[1]);
    io.pod(draw_);
    io.pod(tvmr_); io.pod(fbcr_); io.pod(ptmr_); io.pod(ewdr_); io.pod(ewlr_); io.pod(ewrr_);
    io.pod(edsr_); io.pod(lopr_); io.pod(copr_);
    io.pod(manual_change_); io.pod(manual_erase_);
    io.pod(local_x_); io.pod(local_y_); io.pod(sys_clip_x_); io.pod(sys_clip_y_);
    io.pod(user_clip_x0_); io.pod(user_clip_y0_); io.pod(user_clip_x1_); io.pod(user_clip_y1_);
    io.pod(fb_width_);
}

void Vdp2::sync_state(StateIO& io) {
    io.section(fourcc("VDP2"));
    io.fixed(vram_); io.fixed(cram_); io.arr(regs_);
    io.pod(line); io.pod(vblank); io.pod(hblank); io.pod(odd);
    io.pod(frame_w); io.pod(frame_h);
    if (frame_w < 1 || frame_w > kMaxW || frame_h < 1 || frame_h > kMaxH) { io.ok = false; return; }
    // The last finished picture, so a loaded state shows at once (and as a thumbnail)
    for (int y = 0; y < frame_h; y++) io.raw(&frame[size_t(y) * kMaxW], sizeof(u32) * size_t(frame_w));
}

void Scsp::sync_state(StateIO& io) {
    io.section(fourcc("SCSP"));
    io.fixed(ram_); io.fixed(regs_);
    io.arr(slots_); io.arr(stack_); io.pod(stack_pos_); io.pod(noise_);
    io.arr(timer_count_); io.arr(timer_pre_);
    io.pod(scipd_); io.pod(mcipd_); io.pod(main_irq_line_); io.pod(cpu_on_);
    io.pod(cycle_debt_); io.pod(sample_counter_); io.pod(cd_primed_);
    io.pod(dsp_);
    // 68EC000
    std::vector<u8> ctx(tm_m68k_state_size());
    if (!io.loading) tm_m68k_state_save(ctx.data());
    io.fixed(ctx);
    if (io.loading && io.ok) {
        tm_m68k_state_load(ctx.data());
        dsp_.dirty = true;
        std::lock_guard<std::mutex> lk(out_mtx_);
        out_.clear();  // drop audio generated after the state was taken
    }
}

void CdBlock::sync_state(StateIO& io) {
    io.section(fourcc("CDBK"));
    io.pod(hirq_); io.pod(hirq_mask_); io.arr(cr_); io.arr(cmd_);
    io.pod(status_); io.pod(cur_fad_); io.pod(play_start_); io.pod(play_end_);
    io.pod(playing_); io.pod(audio_); io.pod(repeat_max_); io.pod(repeat_cnt_);
    io.pod(read_accum_); io.pod(report_accum_); io.pod(subq_accum_); io.pod(since_cmd_);
    io.arr(filters_);
    for (auto& part : parts_) {
        u32 n = u32(part.size());
        io.pod(n);
        if (io.loading) {
            part.clear();
            if (n > kMaxBlocks) { io.ok = false; return; }
            for (u32 i = 0; i < n && io.ok; i++) {
                auto s = std::make_unique<Sector>();
                io.pod(*s);
                part.push_back(std::move(s));
            }
        } else {
            for (auto& s : part) io.pod(*s);
        }
    }
    io.pod(cd_conn_); io.pod(last_dest_); io.pod(get_len_); io.pod(put_len_); io.pod(calc_size_);
    io.pod(xfer_); io.vec(xbuf_);
    u64 xpos = xpos_;
    io.pod(xpos);
    xpos_ = size_t(xpos);
    io.pod(xpart_); io.pod(xoffset_); io.pod(xcount_); io.pod(xdelete_);
    io.pod(last_xfer_words_); io.pod(have_last_xfer_);
    io.vec(dir_); io.pod(dir_offset_); io.pod(dir_lba_); io.pod(dir_size_); io.pod(auth_);
    std::lock_guard<std::mutex> lk(audio_mtx_);
    io.deq(cdda_);
}

void HleBios::sync_state(StateIO& io) {
    io.section(fourcc("HLE "));
    io.arr(scu_handlers_);
}

void Cheats::sync_state(StateIO& io) {
    io.section(fourcc("CHT "));
    io.pod(last_lives_); io.pod(last_health_); io.pod(last_vy_);
    if (io.loading) { heli_y_ = fly_x_ = fly_y_ = kNoHeli; last_pad_ = 0; air_jump_used_ = was_in_air_ = false; gold_set_ = golden_fist; }  // not saved (keeps the 0.5 format)
}

// ---------------------------------------------------------------------------------
static constexpr u32 kMagic = 0x54534D54;  // "TMST"

std::vector<u8> Saturn::save_state() {
    StateIO io;
    static size_t last_size = 0;  // grow the buffer once, not field by field
    io.out.reserve(last_size + 4096);
    u32 magic = kMagic, version = kStateVersion;
    io.pod(magic); io.pod(version);
    io.str(game_id);
    io.pod(frame_count); io.pod(audio_acc);
    io.section(fourcc("RAM "));
    io.fixed(bios); io.fixed(lwram); io.fixed(hwram); io.fixed(backup);
    msh2.sync_state(io);
    ssh2.sync_state(io);
    scu.sync_state(io);
    smpc.sync_state(io);
    vdp1.sync_state(io);
    vdp2.sync_state(io);
    scsp.sync_state(io);
    cd.sync_state(io);
    hle.sync_state(io);
    cheats.sync_state(io);
    io.section(fourcc("END "));
    last_size = io.out.size();
    return std::move(io.out);
}

bool Saturn::load_state(const std::vector<u8>& data, std::string& err, bool keep_undo) {
    // Header check first, so a foreign or old file never touches the machine.
    {
        StateIO h(data.data(), data.size());
        u32 magic = 0, version = 0;
        std::string id;
        h.pod(magic); h.pod(version); h.str(id);
        if (!h.ok || magic != kMagic) { err = "not a ThunderMan save state"; return false; }
        if (version != kStateVersion) { err = "save state from an incompatible ThunderMan version"; return false; }
        if (id != game_id) { err = "save state belongs to another game (" + id + ")"; return false; }
    }
    // Keep the current state so a file that turns out damaged half way can be undone.
    std::vector<u8> before;
    if (keep_undo) before = save_state();
    StateIO io(data.data(), data.size());
    u32 magic, version;
    std::string id;
    io.pod(magic); io.pod(version); io.str(id);
    io.pod(frame_count); io.pod(audio_acc);
    io.section(fourcc("RAM "));
    io.fixed(bios); io.fixed(lwram); io.fixed(hwram); io.fixed(backup);
    msh2.sync_state(io);
    ssh2.sync_state(io);
    scu.sync_state(io);
    smpc.sync_state(io);
    vdp1.sync_state(io);
    vdp2.sync_state(io);
    scsp.sync_state(io);
    cd.sync_state(io);
    hle.sync_state(io);
    cheats.sync_state(io);
    io.section(fourcc("END "));
    if (!io.ok) {
        std::string ignored;
        if (!before.empty()) load_state(before, ignored);
        err = "save state is damaged";
        return false;
    }
    return true;
}

}  // namespace thunder
