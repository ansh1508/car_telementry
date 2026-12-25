package com.cartelemetry.app

import org.json.JSONException
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class CarTest {
    private val base = """"sta":null,"tempC":52.25,"boot":7,"up":20000,"mpu":true,"as":0.001,"gs":0.01,
        "gps":{"fix":false,"lat":null,"lon":null,"kmph":0.4,"alt":null,"sats":3,"inView":8,"hdop":99.9,"utc":null},"gap":false,"s0":40,
        "s":[[19990,0,0,9807,100,0,0],[20000,0,0,9807,0,0,0]]"""

    @Test fun readsStatusSamplesAndEvents() {
        val r = parseReply("""{$base,"health":{"score":41,"cause":"Loose part","windows":9,"sev":[0.1,0.59,0.05,0.0]},
            "cfg":{"tempLimit":45,"buzzer":true,"buzzerType":1,"carOn":false,"rx":false},"active":["temp"],
            "events":[{"n":3,"t":15000,"k":"temp","m":"Too hot"}]}""", "1.2.3.4", 1_000_000)
        assertEquals(41, r.lastSeq)
        assertEquals(1f, r.samples[0][4], 1e-4f)
        assertEquals(41, r.state.score)
        assertEquals(45, r.state.tempLimit)
        assertEquals(1, r.state.buzzerType)
        assertTrue(!r.state.carOn && !r.state.receiver)
        assertEquals(setOf("temp"), r.state.active)
        assertEquals(995_000, r.events[0].event.at)
        assertNull("no speed without a GPS fix", r.state.speed)
        val m = motion(r.samples)!!
        assertEquals(0f, m.vibration, 1e-3f)
        assertEquals(0f, m.roll, 1e-3f)
    }

    @Test fun worksWithOlderFirmware() {
        val s = parseReply("{$base}", "x", 0).state
        assertTrue(s.oldFirmware)
        assertNull(s.score)
    }

    @Test(expected = JSONException::class) fun rejectsOtherDevices() { parseReply("""{"hello":"router"}""", "x", 0) }

    @Test fun demoRaisesEachAlarmOncePerLoop() {
        val start = 1_000_000L
        val keys = (0 until 590).flatMap { Demo.state(start + it * 200).second }.map { it.key }
        assertEquals(listOf("health", "overspeed", "temp"), keys.sorted())
    }
}
