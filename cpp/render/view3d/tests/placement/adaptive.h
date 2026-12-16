// Independent of how many physical records back a logical fragment.
void score(const char* name, const Result& r, const Result& lane) {
  ASSERT_EQ(r.entity, lane.entity);
  ASSERT_EQ(r.linear.size(), count * 4);
  ASSERT_EQ(r.rgba8.size(), count * 4);
  Error e;
  for (U i = 0; i < count; ++i) {
    U worst = 0;
    for (U c = 0; c < 3; ++c) {
      const U k = i * 4 + c;
      U delta = std::abs(int(r.rgba8[k]) - int(lane.rgba8[k]));
      double residual = std::bit_cast<float>(r.linear[k]) - std::bit_cast<float>(lane.linear[k]);
      ASSERT_TRUE(std::isfinite(residual));
      worst = std::max(worst, delta);
      e.add(i, delta, residual);
    }
    e.changed += worst != 0;
    e.multiple += worst > 1;
  }
  e.log(name);
}

template<class F>
void adaptive_test(F run, bool replay, bool ordinary) {
  Result raw, lane;
  ASSERT_NO_FATAL_FAILURE(run(Placement::Raw, raw, {.requested=true}));
  if (!replay) {
    ASSERT_NO_FATAL_FAILURE(run(Placement::Lane, lane, {.requested=true}));
    ASSERT_EQ(lane.view_nodes, 2 * raw.view_nodes);
    ASSERT_EQ(lane.probes[6] + lane.probes[14], 0u);
    ASSERT_NO_FATAL_FAILURE(score("raw", raw, lane));
  }
  for (auto mode : {Placement::Adaptive, Placement::Separate, Placement::Sparse}) {
    Result fresh;
    ASSERT_NO_FATAL_FAILURE(run(mode, fresh, {.requested=true}));
    const auto& p = fresh.probes;
    ASSERT_EQ(fresh.entity, raw.entity);
    ASSERT_EQ(fresh.attempts, 1u);
    for (U at : {0,8}) {
      ASSERT_EQ(p[at], raw.probes[at]);
      ASSERT_EQ(p[at+1], raw.probes[at+1]);
      ASSERT_GT(p[at+2], 0u);
      ASSERT_LT(p[at+2], p[at]);
      ASSERT_EQ(p[at+6], 0u);
    }
    ASSERT_GT(p[10], p[8] / 2);
    ASSERT_EQ(p[8] - p[10], p[13]);
    ASSERT_GT(p[11], 0u);
    // A narrow material is not evidence a light hits this draw.
    ASSERT_GE(p[4], p[0] + p[5]);
    ASSERT_LE(p[4], p[0] + 3*p[5]);
    if (ordinary) EXPECT_EQ(p[4], p[0]);
    if (mode == Placement::Adaptive) {
      ASSERT_EQ(fresh.view_nodes, raw.view_nodes);
      ASSERT_EQ(fresh.tail_tickets, raw.tail_tickets);
      ASSERT_GT(p[12], p[9]);  // raw average keeps even the partially hidden lanes
    } else if (mode == Placement::Separate) {
      ASSERT_EQ(fresh.view_nodes, raw.view_nodes + p[9] - p[8]);
      ASSERT_EQ(p[12], p[9]);
    } else {
      ASSERT_GE(fresh.view_nodes, raw.view_nodes);
      ASSERT_LT(fresh.view_nodes, raw.view_nodes + p[9] - p[8]);
      ASSERT_GE(p[12], p[9] + p[11] + fresh.view_nodes - raw.view_nodes);
    }
    if (!replay) {
      const char* name = mode == Placement::Adaptive ? "adaptive" :
                         mode == Placement::Separate ? "separate" : "sparse";
      ASSERT_NO_FATAL_FAILURE(score(name, fresh, lane));
      continue;
    }
    Result shared, retry, suffix;
    ASSERT_NO_FATAL_FAILURE(run(mode, shared, {.enabled=true,.requested=true,.share=true}));
    ASSERT_GT(shared.retained_nodes, 0u);
    ASSERT_NO_FATAL_FAILURE(exact(fresh, shared));
    ASSERT_NO_FATAL_FAILURE(run(mode, retry, {.enabled=true,.requested=true,.share=true,.short_capture=true}));
    ASSERT_EQ(retry.attempts, 2u);
    ASSERT_NO_FATAL_FAILURE(exact(fresh, retry));
    ASSERT_NO_FATAL_FAILURE(run(mode, suffix, {.fail=3}));
    ASSERT_EQ(suffix.attempts, 2u);
    ASSERT_NO_FATAL_FAILURE(exact(fresh, suffix));
  }
}
